/// @file SolNewExpression.cpp
/// new bytes(N), new T[](N), new Contract(...).

#include "builder/ast/calls/SolNewExpression.h"
#include "builder/avm/ExecutionContext.h"
#include "builder/avm/ReentryOverlay.h"
#include "builder/types/ApplicationTarget.h"
#include "builder/solc/SourceAnalysis.h"
#include "builder/solc/SolcFacts.h"
#include "builder/solc/SolcConstFold.h"
#include "builder/calls/ApplicationCall.h"
#include "builder/avm/BuildArtifacts.h"
#include "awst/NameGen.h"

#include <algorithm>
#include "builder/types/TypeMapper.h"
#include "builder/types/Arc4Defaults.h"
#include "builder/types/TypeCoercion.h"
#include "builder/types/ConversionPlan.h"
#include "builder/router/ConstructorWirePlan.h"
#include "builder/router/LifecycleRoutes.h"
#include "builder/abi/EvmAbiEncode.h"
#include "builder/storage/slot/EvmSlotLowering.h"
#include "builder/calls/NativePayment.h"
#include "builder/solc/SolcTypes.h"
#include "AvmLimits.h"
#include "Logger.h"

#include <libsolidity/ast/AST.h>
#include <libsolidity/ast/ASTVisitor.h>

#include <limits>

namespace puyasol::builder
{

using namespace solidity::frontend;

namespace
{
/// Child creation's state schema fields: CompiledContract items 3 to 6.
constexpr char const* childSchemaFields[] = {"GlobalNumUint", "GlobalNumByteSlice", "LocalNumUint", "LocalNumByteSlice"};
/// What a created contract gets for what it does after its construction (storage it grows into, copies it creates,
/// calls to linked libraries), which no computation covers (microAlgos).
constexpr uint64_t childAllowance = 4'000'000;
}

std::shared_ptr<awst::Expression> SolNewExpression::allocationSize(uint64_t capacity)
{
	auto size = CallOperands::evaluate(m_ctx, *arguments().at(0), m_loc);
	size = IntCoercion::checkedAllocationSizeToUint64(m_ctx.preEffects(), std::move(size), m_loc);
	m_ctx.preEffects().push_back(awst::makeAssertStatement(awst::makeNumericCompare(size, awst::NumericComparison::Lte,
			awst::makeIntegerConstant(capacity, m_loc), m_loc), m_loc, "allocation exceeds AVM value capacity"));
	return size;
}

std::shared_ptr<awst::Expression> SolNewExpression::handleNewBytes()
{
	auto zero = awst::makeBzero(allocationSize(avm::maxAvmBytesSize), m_loc);
	auto const* resultType = m_ctx.typeMapper.map(m_call.annotation().type);
	if (resultType == awst::WType::bytesType()) return zero;
	return awst::makeReinterpretCast(std::move(zero), resultType, m_loc);
}

std::shared_ptr<awst::Expression> SolNewExpression::handleNewArray()
{
	auto const* array = typeAs<ArrayType>(m_call.annotation().type);
	solAssert(array, "`new` of an array without an array type");
	auto const* resultType = m_ctx.typeMapper.map(array);
	auto const* elemType = m_ctx.typeMapper.mapSolTypeToARC4(array->baseType());
	auto const shape = builder::arc4ArrayAllocation(resultType, elemType).value_or(builder::Arc4ArrayAllocation{
		resultType->kind() == awst::WTypeKind::ARC4DynamicArray ? 2u : 0u});
	bool const packedBool = shape.packedBool;
	uint64_t const capacity = shape.capacity();
	auto size = allocationSize(capacity);

	// Zero default elements — bools bit-packed; uintN, bytesN, address and
	// static structs or arrays of those as zero bytes — take a header and one
	// `bzero` body for any count, instead of n encoded defaults (an N-word
	// `pushbytes` up to 4 KB per site) or the quadratic extend loop below.
	bool const zeroFill = packedBool || (!builder::arc4IsDynamic(elemType) && [&] {
		auto const bytes = builder::arc4DefaultEncoding(elemType);
		return bytes && std::all_of(bytes->begin(), bytes->end(), [](uint8_t b) { return b == 0; });
	}());
	if (zeroFill)
	{
		auto byteLen = packedBool
			? awst::makeUInt64BinOp(
				awst::makeUInt64BinOp(size, awst::UInt64BinaryOperator::Add,
					awst::makeIntegerConstant(7, m_loc), m_loc),
				awst::UInt64BinaryOperator::FloorDiv, awst::makeIntegerConstant(8, m_loc), m_loc)
			: awst::makeUInt64BinOp(size, awst::UInt64BinaryOperator::Mult,
				awst::makeIntegerConstant(shape.elementBytes, m_loc), m_loc);
		std::shared_ptr<awst::Expression> value = awst::makeBzero(std::move(byteLen), m_loc);
		if (shape.header)
			value = awst::makeConcat(awst::makeExtract(awst::makeItob(size, m_loc), 6, 2, m_loc),
				std::move(value), m_loc);
		return awst::makeReinterpretCast(std::move(value), resultType, m_loc);
	}

	auto initial = awst::makeNewArray(resultType, m_loc);
	// solc rational facts are safe to fold; a local initializer is not proof
	// that the local still has that value at this allocation site.
	if (auto count = SolcConstFold::integerValue(*arguments()[0]); count && *count >= 0)
	{
		auto const& n = *count;
		if (n <= capacity && shape.bytes(static_cast<uint64_t>(n)) <= 4000)
		{
			for (uint64_t i = 0; i < n; ++i)
				initial->values.push_back(TypeCoercion::makeDefaultValue(elemType, m_loc));
			return initial;
		}
	}

	auto const suffix = std::to_string(awst::NameGen::next("SolNewExpression.rtArrayCounter"));
	auto arr = awst::makeVarExpression(awst::generatedName("__rt_arr_") + suffix, resultType, m_loc);
	auto idx = awst::makeVarExpression(awst::generatedName("__rt_idx_") + suffix, awst::WType::uint64Type(), m_loc);
	m_ctx.preEffects().push_back(awst::makeAssignmentStatement(arr, std::move(initial), m_loc));
	m_ctx.preEffects().push_back(awst::makeAssignmentStatement(idx, awst::makeZero(m_loc), m_loc));
	auto body = awst::makeBlock(m_loc, {awst::makeExpressionStatement(awst::makeArrayPushOne(arr,
		TypeCoercion::makeDefaultValue(elemType, m_loc), resultType, m_loc), m_loc)});
	m_ctx.preEffects().push_back(awst::makeCountedWhile(idx, size, std::move(body), m_loc));
	return arr;
}

std::shared_ptr<awst::Expression> SolNewExpression::toAwst()
{
	auto* resultType = m_ctx.typeMapper.map(m_call.annotation().type);

	if (resultType == awst::WType::stringType() || (resultType && resultType->kind() == awst::WTypeKind::Bytes))
		return handleNewBytes();

	if (resultType && (resultType->kind() == awst::WTypeKind::ARC4StaticArray
		|| resultType->kind() == awst::WTypeKind::ARC4DynamicArray))
		return handleNewArray();

	// new Contract(...) — deploy child contract via inner app creation transaction.
	// The deployment artifact pass supplies the child's compiled programs.
	rejectCreate2Salt();

	auto const& funcExpr = funcExpression();
	if (auto const* newExpr = SolcFacts::expressionAs<NewExpression>(&funcExpr))
		if (auto const* contractType = typeAs<ContractType>(newExpr->typeName().annotation().type))
			return handleNewContract(*contractType);

	Logger::instance().error("unsupported `new` expression", m_loc);
	return awst::makeVoidConstant(m_loc);
}

// ── new Contract(...) stages, in emission order ──────────────────────

void SolNewExpression::rejectCreate2Salt()
{
	// `new C{salt:s}(...)` is CREATE2. CREATE2's address derivation (salt+initcode
	// hash) has no AVM equivalent — fail loud rather than silently wrong-lower.
	auto const* type = typeAs<FunctionType>(m_call.expression().annotation().type);
	if (type && type->saltSet())
		Logger::instance().error(
			"`new C{salt: ...}(...)` (CREATE2) is not supported on AVM. "
			"CREATE2's deterministic address derivation (salt + initcode "
			"hash) has no AVM equivalent — app IDs are assigned "
			"sequentially by the chain at inner-app-create time, so a "
			"salt-derived address can't be pre-computed. Use plain "
			"`new C(...)` if you don't need address prediction.",
			m_loc);
}

std::shared_ptr<awst::Expression> SolNewExpression::handleNewContract(
	ContractType const& _contractType)
{
	// The child's artifacts, deploy template and box go by its artifact name (its qualified stem when another
	// contract has its name). The backend compiles the child first (CompiledContract); its Contract root id is
	// the solc fully qualified name.
	auto const childRef = _contractType.contractDefinition().fullyQualifiedName();
	std::string childName = m_ctx.typeMapper.analysis().artifactName(_contractType.contractDefinition());
	// --child-programs-via-box: the deploy template pins the program of a child read from a box.
	if (m_ctx.typeMapper.program().childrenViaBox) m_ctx.typeMapper.artifacts().childContracts.insert(childName);
	auto const* function = m_scope.function ? m_scope.function->sourceFunction : nullptr;
	auto const* library = function && function->libraryFunction() && function->isPublic()
		? function->annotation().contract : nullptr;
	m_ctx.typeMapper.artifacts().creationSites.try_emplace(childName, BuildArtifacts::CreationSite{m_loc,
		library ? library->name() + "." + function->name() : std::string()});

	auto const* childCtor = _contractType.contractDefinition().constructor();
	// THE postInit decision — the SAME SourceAnalysis::needsPostInit the child compiles
	// with (a constructor anywhere in its hierarchy, a mutable state initializer, or
	// creation code that needs the application), so
	// the caller calls __postInit exactly when the child defers its init to it.
	auto const childId = _contractType.contractDefinition().id();
	bool childHasPostInit = m_ctx.typeMapper.analysis().needsPostInit(_contractType.contractDefinition());

	// A constructor anywhere in the hierarchy forces __postInit, so a
	// non-deferred child takes no arguments.
	ConstructorWirePlan wire(m_ctx.typeMapper, childCtor);
	// Solidity evaluates options and source arguments before creating the child.
	// Encoding consumes those captured operands; funding/postInit never re-lower them.
	auto callValue = extractCallValue();
	auto values = CallOperands::buildAbiArguments(m_ctx, m_scope, m_call, m_loc,
		[&](std::shared_ptr<awst::Expression> value, Expression const& source, size_t i) {
			auto const& parameter = wire.parameters.at(i);
			return EvmSlotLowering::convertOperand(m_ctx, m_scope, std::move(value), source.annotation().type,
				parameter.declaration->type(), parameter.type, ConversionContext::Argument, m_loc);
		});
	auto applicationArgs = childHasPostInit ? buildChildArgs(wire, childCtor, std::move(values)) : nullptr;

	// Build inner appl create transaction with the compiled child programs
	auto create = awst::makeInnerTxnFields(6, m_loc);
	ExecutionContext::setSender(m_ctx.typeMapper, *create, m_loc);
	// The app ids of the libraries the child needs, which its program keeps in globals: the arguments of its create
	// call, in library-name order (ContractBuilder::storeLibraryIds).
	if (auto const libraries = m_ctx.typeMapper.analysis().libraryIdsNeeded(_contractType.contractDefinition());
		!libraries.empty())
	{
		auto ids = awst::makeTupleExpression(nullptr, m_loc);
		for (auto const& library: libraries)
			ids->items.push_back(awst::makeItob(ExecutionContext::libraryId(m_ctx.typeMapper, library, m_loc), m_loc));
		ids->wtype = m_ctx.typeMapper.createType<awst::WTuple>(
			std::vector<awst::WType const*>(ids->items.size(), awst::WType::bytesType()));
		create->fields["ApplicationArgs"] = std::move(ids);
	}
	for (int i = 0; i < 4; ++i)
		create->fields[childSchemaFields[i]] = compiledChild(childRef, 3 + i);
	bool const ownCreator = childGetsOwnCreator(_contractType.contractDefinition());
	bool const publishes = childPublishes(_contractType.contractDefinition());
	// --child-programs-via-box: the box's pages go straight into the create in a
	// loop (emitBoxChildCreate); a child that publishes its program also publishes them.
	bool const viaBox = m_ctx.typeMapper.program().childrenViaBox;
	bool const pageLoop = viaBox && !publishes;
	auto pages = pageLoop ? nullptr : buildChildApprovalPages(childName, childRef);
	std::vector<std::shared_ptr<awst::Expression>> publishedPages;
	// Its delegate box publishes its runtime-only program (compiled like the
	// child's own; with --child-programs-via-box, the deployed program).
	if (publishes && !viaBox)
	{
		auto const runtimeName = childName + ExecutionContext::runtimeSuffix;
		auto runtimePages = buildChildApprovalPages(runtimeName, childRef + ExecutionContext::runtimeSuffix);
		// The delegate box keeps its two-page (8 KiB) format.
		for (size_t i = 0; i < runtimePages->items.size() && i < 2; ++i)
			publishedPages.push_back(std::move(runtimePages->items[i]));
	}
	else if (publishes)
		for (auto& page: pages->items)
		{
			auto local = awst::makePinned(m_ctx.preEffects(), "__child_page_", "SolNewExpression.page", std::move(page), m_loc);
			page = local;
			publishedPages.push_back(local);
		}
	if (pages) create->fields["ApprovalProgramPages"] = pages;

	// Clear programs are one page (`return true`). The extra pages are the
	// compiled program's: a box-provisioned program that needs more fails the create.
	create->fields["ClearStateProgram"] = awst::makeTupleItem(compiledChild(childRef, 1), 0, awst::WType::bytesType(), m_loc);
	create->fields["ExtraProgramPages"] = compiledChild(childRef, 2);

	// A child that creates copies or publishes its program gets its own never-used
	// creator, rekeyed to it for good (as a top-level deployment), so it keeps
	// delegation powers and no two children share a box family. See createGhostCreator.
	std::shared_ptr<awst::Expression> helperId, ghost;
	if (ownCreator)
	{
		std::tie(helperId, ghost) = createGhostCreator(creationDeposit(childRef));
		create->fields["Sender"] = ghost;
		// This contract is the child's deployer (its constructor's msg.sender).
		create->fields["Accounts"] = awst::makeTupleExpression(m_ctx.typeMapper.createType<awst::WTuple>(
			std::vector<awst::WType const*>{awst::WType::accountType()}, std::nullopt), m_loc,
			{ExecutionContext::appAddress(m_ctx.typeMapper.program(), awst::WType::accountType(), m_loc)});
	}

	// Submit the inner transaction
	if (pageLoop)
		emitBoxChildCreate(*create, childName);
	else
		m_ctx.preEffects().push_back(awst::makeSubmitStatement({std::move(create)}, m_loc));

	// Read CreatedApplicationID via itxn intrinsic and save to temp var
	// because subsequent fund txn would clobber the itxn context.
	auto createdAppId = awst::makePinned(m_ctx.preEffects(), "__new_app_id_", "SolNewExpression.newAppIdCounter",
		awst::makeItxn("CreatedApplicationID", awst::WType::uint64Type(), m_loc), m_loc);

	// The child's funding (childFunding) is more than the minimum balance of an account at every `new`: say what and why.
	std::shared_ptr<awst::Expression> publishedLength;
	for (auto const& page: publishedPages)
	{
		std::shared_ptr<awst::Expression> length = awst::makeLen(page, m_loc);
		if (publishedLength)
			length = awst::makeUInt64BinOp(std::move(publishedLength), awst::UInt64BinaryOperator::Add, std::move(length),
				m_loc);
		publishedLength = std::move(length);
	}
	auto const& child = _contractType.contractDefinition();
	std::set<int64_t> creating;
	std::vector<std::string> uncounted;
	auto funding = childFunding(child, std::move(publishedLength), creating, uncounted);
	auto const sites = m_ctx.typeMapper.analysis().creationSites(childId);
	auto const declared = m_ctx.typeMapper.analysis().declaredStorageDeposit(child);
	std::string message = "`new " + child.name() + "` funds " + child.name() + "'s account from this contract's: "
		+ std::to_string(avm::minBalance) + " microAlgos (the minimum balance of an account), "
		+ (declared ? std::to_string(declared) + " for the boxes of its declared variables, " : "")
		+ (publishes ? "the deposit of the program it publishes, " : "")
		+ (std::any_of(sites.begin(), sites.end(), [](auto const& _site) { return !_site.repeated; })
			? "the deposits and funding of the contracts it creates, " : "")
		+ "and " + std::to_string(childAllowance) + " for what it stores, copies or calls after its construction, "
		"which no computation covers (Costs the escrow pays).";
	if (!uncounted.empty())
	{
		message += " Not counted, as one call can run them more than once:";
		for (size_t i = 0; i < uncounted.size(); ++i) message += (i ? "; " : " ") + uncounted[i];
		message += ".";
	}
	Logger::instance().warning(message, m_loc);
	emitChildFunding(createdAppId, std::move(funding));

	// While G is still ours: publish the child's program (the copies of it run
	// it), run its constructor, then hand G to it for good.
	if (publishes)
		publishChildProgram(ghost, createdAppId, publishedPages);

	if (childHasPostInit)
		emitChildPostInit(createdAppId, std::move(applicationArgs), std::move(callValue),
			m_ctx.typeMapper.analysis().constructorReadsMessageData(childId));
	if (ghost)
		retireGhostCreator(helperId, ghost, createdAppId);
	ApplicationCall::setReturnData(m_ctx.typeMapper, awst::makeBytesConstant({}, m_loc),
		m_loc, m_ctx.preEffects());

	// Return as applicationType (avoids address-hash conversion for calls).
	return awst::makeAsApplication(std::move(createdAppId), m_loc);
}

namespace
{
/// The ghost-creator helper (TEAL v10, 50 bytes): approves its creation;
/// called by its creator (NoOp), rekeys its escrow to the calling app; the
/// creator deletes it. The bytes of GhostCreatorHelper.approval.teal and
/// GhostCreatorHelper.clear.teal beside this file, which a framework test
/// (test_embedded_programs.py) assembles and compares with these literals.
constexpr char const* ghostHelperProgram =
	"0a20020001311841002631003209124431198105124000183119221244b123b210320ab20722b208320eb22022b201b32343";
constexpr char const* ghostHelperClear = "0a8101";

} // namespace

std::pair<std::shared_ptr<awst::Expression>, std::shared_ptr<awst::Expression>>
SolNewExpression::createGhostCreator(std::shared_ptr<awst::Expression> _childMbr)
{
	// AVM cannot mint a keypair, but an app escrow is a keyless account: a
	// helper app H hands its escrow G to us, G creates the child (its first
	// and only app), and G is rekeyed to the child (retireGhostCreator).
	auto& out = m_ctx.preEffects();
	auto pin = [&](char const* tag, std::shared_ptr<awst::Expression> value) {
		return awst::makePinned(out, std::string("__ghost_") + tag + "_", "SolNewExpression.ghost", std::move(value), m_loc);
	};
	auto u64 = [&](uint64_t v) { return awst::makeIntegerConstant(v, m_loc); };
	auto helper = ApplicationCall::callFields(m_ctx.typeMapper,
		awst::makeOnCompletionConstant(awst::OnCompletionAction::NoOp, m_loc), m_loc);
	helper->fields["ApprovalProgram"] = awst::makeBytesConstant(solidity::util::fromHex(ghostHelperProgram), m_loc);
	helper->fields["ClearStateProgram"] = awst::makeBytesConstant(solidity::util::fromHex(ghostHelperClear), m_loc);
	out.push_back(awst::makeSubmitStatement({std::move(helper)}, m_loc));
	auto helperId = pin("helper", awst::makeItxn("CreatedApplicationID", awst::WType::uint64Type(), m_loc));
	auto ghost = pin("creator", ApplicationTarget::escrow(helperId, "ghost creator has no address", m_loc));

	// G holds its own minimum balance and the child's (charged to a creator).
	auto fund = paymentFields(m_ctx.typeMapper, ghost,
		awst::makeUInt64BinOp(u64(avm::minBalance), awst::UInt64BinaryOperator::Add, std::move(_childMbr), m_loc),
		m_loc);
	auto handOver = ApplicationCall::callFields(m_ctx.typeMapper,
		awst::makeOnCompletionConstant(awst::OnCompletionAction::NoOp, m_loc), m_loc);
	handOver->fields["ApplicationID"] = awst::makeAsApplication(helperId, m_loc);
	out.push_back(awst::makeSubmitStatement({std::move(fund), std::move(handOver)}, m_loc));
	return {std::shared_ptr<awst::Expression>(helperId), std::shared_ptr<awst::Expression>(ghost)};
}

void SolNewExpression::publishChildProgram(std::shared_ptr<awst::Expression> const& _ghost,
	std::shared_ptr<awst::Expression> const& _childId, std::vector<std::shared_ptr<awst::Expression>> const& _pages)
{
	// The child's creator-gated __provisionChildProg, sent by G: each ≤4 KiB
	// page in three ≤1900-byte chunks (a call's arguments stay under the 2,048 bytes
	// it carries without a fee surcharge).
	constexpr uint64_t chunk = 1900;
	auto u64 = [&](uint64_t v) { return awst::makeIntegerConstant(v, m_loc); };
	// The child's route: a keccak selector and one EVM body, or the ARC-4 method.
	auto const parameters = lifecycleParameterTypes(LifecycleRoute::ProvisionChildProg, nullptr);
	auto selector = [&]() -> std::shared_ptr<awst::Expression> {
		if (m_ctx.typeMapper.profile().contractAbi == ContractAbi::Evm)
			return awst::makeBytesConstant(lifecycleSelector(LifecycleRoute::ProvisionChildProg, parameters), m_loc);
		return awst::makeMethodConstant(
			"__provisionChildProg(byte[],uint64,uint64,byte[])void", awst::WType::bytesType(), m_loc);
	};
	auto minU64 = [&](std::shared_ptr<awst::Expression> a, std::shared_ptr<awst::Expression> b) {
		return awst::makeConditional(awst::makeNumericCompare(a, awst::NumericComparison::Lt, b, m_loc),
			a, b, awst::WType::uint64Type(), m_loc);
	};
	std::shared_ptr<awst::Expression> total = u64(0);
	for (auto const& page: _pages)
		total = awst::makeUInt64BinOp(std::move(total), awst::UInt64BinaryOperator::Add, awst::makeLen(page, m_loc), m_loc);
	std::vector<std::shared_ptr<awst::Expression>> group;
	std::shared_ptr<awst::Expression> pageStart = u64(0);
	for (auto const& page: _pages)
	{
		for (uint64_t k = 0; k < 3; ++k)
		{
			auto start = minU64(u64(k * chunk), awst::makeLen(page, m_loc));
			auto size = minU64(u64(chunk), awst::makeUInt64BinOp(awst::makeLen(page, m_loc),
				awst::UInt64BinaryOperator::Sub, start, m_loc));
			auto call = awst::makeInnerTxnFields(6, m_loc);
			call->fields["Sender"] = _ghost;
			call->fields["ApplicationID"] = awst::makeAsApplication(_childId, m_loc);
			call->fields["OnCompletion"] = awst::makeOnCompletionConstant(awst::OnCompletionAction::NoOp, m_loc);
			auto offset = awst::makeUInt64BinOp(pageStart, awst::UInt64BinaryOperator::Add, start, m_loc);
			auto chunkBytes = awst::makeExtract3(page, start, std::move(size), m_loc);
			call->fields["ApplicationArgs"] = ApplicationCall::encodeArguments(m_ctx.typeMapper, selector(), parameters,
				{awst::makeUtf8BytesConstant(ExecutionContext::delegateBoxName, m_loc), total, std::move(offset),
					std::move(chunkBytes)}, m_loc, m_ctx.preEffects());
			group.push_back(std::move(call));
		}
		pageStart = awst::makeUInt64BinOp(std::move(pageStart), awst::UInt64BinaryOperator::Add,
			awst::makeLen(page, m_loc), m_loc);
	}
	m_ctx.preEffects().push_back(awst::makeSubmitStatement(std::move(group), m_loc));
}

void SolNewExpression::retireGhostCreator(std::shared_ptr<awst::Expression> const& _helperId,
	std::shared_ptr<awst::Expression> const& _ghost, std::shared_ptr<awst::Expression> const& _childId)
{
	auto rekey = ExecutionContext::rekeyPayment([&] { return _ghost; },
		ApplicationTarget::escrow(_childId, "created application has no address", m_loc), m_loc);
	auto remove = ApplicationCall::callFields(m_ctx.typeMapper,
		awst::makeOnCompletionConstant(awst::OnCompletionAction::DeleteApplication, m_loc), m_loc);
	remove->fields["ApplicationID"] = awst::makeAsApplication(_helperId, m_loc);
	m_ctx.preEffects().push_back(awst::makeSubmitStatement({std::move(rekey), std::move(remove)}, m_loc));
}

std::shared_ptr<awst::Expression> SolNewExpression::compiledChild(std::string const& _contract, int _item)
{
	auto* bytesT = awst::WType::bytesType();
	auto* u64T = awst::WType::uint64Type();
	// A program is up to 16 KiB: four 4 KiB page values.
	auto* pagesT = m_ctx.typeMapper.createType<awst::WTuple>(
		std::vector<awst::WType const*>(avm::maxProgramPageValues, bytesT), std::nullopt);
	auto* compiledT = m_ctx.typeMapper.createType<awst::WTuple>(
		std::vector<awst::WType const*>{pagesT, pagesT, u64T, u64T, u64T, u64T, u64T}, std::nullopt);
	return awst::makeTupleItem(awst::makeCompiledContract(_contract, compiledT, m_loc), _item, _item < 2 ? pagesT : u64T, m_loc);
}

namespace
{
/// The box a child's program is provisioned in: "__cp_" ++ its name, cut to the 64 bytes of a box name, and one
/// byte shorter when it would have the storage-slot key length.
std::string childBoxName(std::string const& _childName)
{
	std::string key = "__cp_" + _childName;
	if (key.size() > avm::maxAppKeyLen) key.resize(avm::maxAppKeyLen);
	if (ExecutionContext::isSlotKeyLength(key.size())) key.pop_back();
	return key;
}
} // namespace

std::shared_ptr<awst::Expression> SolNewExpression::childBoxKey(std::string const& _childName)
{
	auto const key = childBoxName(_childName);
	auto& children = m_ctx.typeMapper.artifacts().contract().boxProvisionedChildren;
	if (!children.contains(_childName))
	{
		for (auto const& other: children)
			if (childBoxName(other) == key)
				Logger::instance().error("--child-programs-via-box: " + _childName + " and " + other
					+ " share the box key \"" + key + "\"; rename one", m_loc);
		if (key != "__cp_" + _childName)
			Logger::instance().warning("--child-programs-via-box: the program of " + _childName + " goes in the box \""
				+ key + "\" (the name is cut: \"__cp_" + _childName + "\" "
				+ (5 + _childName.size() > avm::maxAppKeyLen ? "is longer than the 64 bytes of a box name"
					: "has a storage-slot key length")
				+ "); the deployer provisions that box", m_loc);
		children.insert(_childName);
	}
	return awst::makeUtf8BytesConstant(key, m_loc);
}

std::shared_ptr<awst::Expression> SolNewExpression::childBoxApp()
{
	// The child program is code: a --delegatable copy reads it from the code
	// app's box, not its own (it has none).
	auto const& program = m_ctx.typeMapper.program();
	return program.runsAsCopy() ? ExecutionContext::codeAppId(program, m_loc) : nullptr;
}

std::shared_ptr<awst::Expression> SolNewExpression::childBoxLength(std::shared_ptr<awst::Expression> _key)
{
	auto app = childBoxApp();
	auto call = awst::makeIntrinsicCall(app ? "app_box_len" : "box_len", awst::withFlag(awst::WType::uint64Type()), m_loc);
	if (app) call->stackArgs.push_back(std::move(app));
	call->stackArgs.push_back(std::move(_key));
	return awst::makeTupleItem(std::move(call), 0, awst::WType::uint64Type(), m_loc);
}

void SolNewExpression::emitBoxChildCreate(awst::CreateInnerTransaction const& _create, std::string const& _childName)
{
	// Raw itxn ops: a loop appends the box's pages (ceil(len / 4096) of them)
	// to ApprovalProgramPages, between itxn_begin and submit. The box holds
	// what the creator last provisioned (options.md, --child-programs-via-box).
	auto& out = m_ctx.preEffects();
	auto key = childBoxKey(_childName);
	auto length = awst::makePinned(out, "__child_len_", "SolNewExpression.boxChild", childBoxLength(key), m_loc);
	awst::pushRawOp(out, "itxn_begin", m_loc);
	for (auto const& [name, value]: _create.fields)
		if (auto const* items = dynamic_cast<awst::TupleExpression const*>(value.get()))
			for (auto const& item: items->items) awst::pushItxnField(out, name, item, m_loc);
		else
			awst::pushItxnField(out, name, value, m_loc);
	ExecutionContext::appendProgramPages(childBoxApp(), key, length, out, m_loc, 0);
	awst::pushRawOp(out, "itxn_submit", m_loc);
}

std::shared_ptr<awst::TupleExpression> SolNewExpression::buildChildApprovalPages(
	std::string const& _childName, std::string const& _contract)
{
	// ApprovalProgramPages = four ≤4096-byte pages: a single AVM stack
	// value (and bytecblock constant) caps at 4096 bytes while a program
	// can reach 16 KiB. Sources:
	//   default: the compiled program's pages (trailing pages are empty
	//     for small children);
	//   --child-programs-via-box: slices of the deployer-provisioned
	//     "__cp_<Child>" box (the program never enters the parent
	//     bytecode — 16KB-cap relief). Page split at runtime from
	//     box_len; box_extract(key, len, 0) is valid for an empty
	//     tail, so no branch on the extract itself.
	auto pages = awst::makeTupleExpression(nullptr, m_loc);
	if (m_ctx.typeMapper.program().childrenViaBox)
	{
		// A delegatable child also publishes its pages: read each one through a
		// shared helper (empty past the end; box_extract(key, len, 0) is valid).
		auto const* bytesT = awst::WType::bytesType();
		auto const* u64T = awst::WType::uint64Type();
		auto pageId = outlinedHelper(m_ctx.typeMapper.artifacts(), "child-program-page",
			[] { return std::string("__puyasol_child_page"); },
			{{"key", bytesT, m_loc}, {"offset", u64T, m_loc}}, bytesT, false, m_loc, [&](awst::Block& body) {
				auto key = [&] { return awst::makeVarExpression("key", bytesT, m_loc); };
				auto length = awst::makeVarExpression("length", u64T, m_loc);
				body.body.push_back(awst::makeAssignmentStatement(length, childBoxLength(key()), m_loc));
				auto offset = awst::makeVarExpression("offset", u64T, m_loc);
				body.body.push_back(awst::makeAssignmentStatement(offset, awst::makeConditional(awst::makeNumericCompare(
					offset, awst::NumericComparison::Gt, length, m_loc), length, offset, u64T, m_loc), m_loc));
				body.body.push_back(awst::makeReturnStatement(
					ExecutionContext::programPage(childBoxApp(), key(), offset, length, m_loc), m_loc));
			});
		auto key = childBoxKey(_childName);
		for (int page = 0; page < avm::maxProgramPageValues; ++page)
		{
			auto call = awst::makeSubroutineCall(awst::SubroutineID{pageId}, bytesT, m_loc);
			awst::pushCallArg(call->args, "key", key);
			awst::pushCallArg(call->args, "offset",
				awst::makeIntegerConstant(avm::maxAvmBytesSize * static_cast<uint64_t>(page), m_loc));
			pages->items.push_back(
				awst::makePinned(m_ctx.preEffects(), "__child_page_", "SolNewExpression.page", std::move(call), m_loc));
		}
	}
	else
		for (int page = 0; page < avm::maxProgramPageValues; ++page)
			pages->items.push_back(awst::makeTupleItem(compiledChild(_contract, 0), page, awst::WType::bytesType(), m_loc));
	pages->wtype = m_ctx.typeMapper.createType<awst::WTuple>(
		std::vector<awst::WType const*>(pages->items.size(), awst::WType::bytesType()), std::nullopt);
	return pages;
}

std::shared_ptr<awst::TupleExpression> SolNewExpression::buildChildArgs(
	ConstructorWirePlan const& wire, solidity::frontend::FunctionDefinition const* childCtor,
	std::vector<std::shared_ptr<awst::Expression>> values)
{
	auto args = awst::makeTupleExpression(nullptr, m_loc);
	if (m_ctx.typeMapper.profile().contractAbi == ContractAbi::Evm)
	{
		// The child's `__postInit` is an EVM route: keccak selector, one EVM body.
		auto const types = lifecycleParameterTypes(LifecycleRoute::PostInit, childCtor);
		args->items.push_back(awst::makeBytesConstant(lifecycleSelector(LifecycleRoute::PostInit, types), m_loc));
		if (!types.empty())
			args->items.push_back(m_ctx.emitSequencedOperand({},
				encodeEvmAbi(m_ctx.typeMapper, types, std::move(values), m_loc, m_ctx.preEffects()), true, m_loc));
		args->wtype = m_ctx.typeMapper.createType<awst::WTuple>(
			std::vector<awst::WType const*>(args->items.size(), awst::WType::bytesType()), std::nullopt);
		return args;
	}
	args->items.push_back(awst::makeMethodConstant(wire.postInitSignature(), awst::WType::bytesType(), m_loc));
	ApplicationCall::appendArc4Arguments(m_ctx.typeMapper, args->items, values.size(), [&](size_t i) {
		auto encoded = m_ctx.emitSequencedOperand({}, wire.encode(i, std::move(values[i]), m_loc), true, m_loc);
		return std::pair{std::move(encoded), values.size() > 15 && i >= 14 ? wire.arc4Type(i) : nullptr};
	}, m_loc);
	return m_ctx.typeMapper.makeTuple(std::move(args->items), m_loc);
}

bool SolNewExpression::childCreatesCopies(ContractDefinition const& _child) const
{
	// Its roles as its own program takes them (CompilationSession::beginProgram): --self-calls gives a contract that
	// calls itself both.
	auto const& analysis = m_ctx.typeMapper.analysis();
	auto const& profile = m_ctx.typeMapper.profile();
	bool const calls = profile.delegateCalls
		|| (profile.selfCalls && !_child.isLibrary() && analysis.contractSelfCalls(_child.id()));
	return calls && (analysis.reachesAny(analysis.callablesThatDelegate, _child.id())
		|| analysis.contractSelfCalls(_child.id()));
}

bool SolNewExpression::childPublishes(ContractDefinition const& _child) const
{
	auto const& analysis = m_ctx.typeMapper.analysis();
	auto const& profile = m_ctx.typeMapper.profile();
	bool const target = profile.delegatable
		|| (profile.selfCalls && !_child.isLibrary() && analysis.contractSelfCalls(_child.id()));
	return target && (profile.delegatableChildren || childCreatesCopies(_child));
}

bool SolNewExpression::childGetsOwnCreator(ContractDefinition const& _child) const
{
	return childCreatesCopies(_child) || childPublishes(_child);
}

std::shared_ptr<awst::Expression> SolNewExpression::creationDeposit(std::string const& _contract)
{
	auto deposit = awst::makeUInt64BinOp(awst::makeIntegerConstant(avm::appFlatParamsMinBalance, m_loc),
		awst::UInt64BinaryOperator::Mult, awst::makeUInt64BinOp(awst::makeOne(m_loc), awst::UInt64BinaryOperator::Add,
			compiledChild(_contract, 2), m_loc), m_loc);
	for (int i = 0; i < 4; ++i)
		deposit = awst::makeUInt64BinOp(std::move(deposit), awst::UInt64BinaryOperator::Add, awst::makeUInt64BinOp(
			compiledChild(_contract, 3 + i), awst::UInt64BinaryOperator::Mult,
			awst::makeIntegerConstant(avm::schemaMinBalancePerEntry
				+ (std::string(childSchemaFields[i]).find("Uint") != std::string::npos
					? avm::schemaUintMinBalance : avm::schemaBytesMinBalance), m_loc),
			m_loc), m_loc);
	return deposit;
}

std::shared_ptr<awst::Expression> SolNewExpression::childFunding(ContractDefinition const& _child,
	std::shared_ptr<awst::Expression> _publishedLength, std::set<int64_t>& _creating,
	std::vector<std::string>& _uncounted)
{
	auto const& analysis = m_ctx.typeMapper.analysis();
	auto u64 = [&](uint64_t _value) { return awst::makeIntegerConstant(_value, m_loc); };
	auto add = [&](std::shared_ptr<awst::Expression> _a, std::shared_ptr<awst::Expression> _b) {
		return awst::makeUInt64BinOp(std::move(_a), awst::UInt64BinaryOperator::Add, std::move(_b), m_loc);
	};
	std::shared_ptr<awst::Expression> funding = u64(avm::minBalance + analysis.declaredStorageDeposit(_child)
		+ childAllowance);
	if (childPublishes(_child))
	{
		// Its __cp_$delegate box holds a byte of authorities and the program; a contract another one creates
		// publishes its runtime program in the two-page (8 KiB) format.
		if (!_publishedLength) _publishedLength = u64(2 * avm::maxAvmBytesSize);
		uint64_t const nameAndFlags = std::string(ExecutionContext::delegateBoxName).size() + 1;
		funding = add(std::move(funding), add(u64(avm::boxFlatMinBalance + avm::boxByteMinBalance * nameAndFlags),
			awst::makeUInt64BinOp(u64(avm::boxByteMinBalance), awst::UInt64BinaryOperator::Mult,
				std::move(_publishedLength), m_loc)));
	}
	_creating.insert(_child.id());
	for (auto const& site: analysis.creationSites(_child.id()))
	{
		std::string const created = site.created->name();
		if (site.repeated || _creating.count(site.created->id()))
		{
			_uncounted.push_back(_child.name() + " creates " + created + " in a loop or a recursion");
			continue;
		}
		// Its application, extra pages and schema raise the child's minimum balance; a delegatable one is created
		// by an account of its own, which the child funds with that and its own minimum balance, through a helper
		// application whose deposit returns when it is deleted.
		funding = add(std::move(funding), creationDeposit(site.created->fullyQualifiedName()));
		if (childGetsOwnCreator(*site.created))
			funding = add(std::move(funding), u64(avm::minBalance + avm::appFlatParamsMinBalance));
		funding = add(std::move(funding), childFunding(*site.created, nullptr, _creating, _uncounted));
		// A value sent with it comes from the child's balance too.
		if (auto const* options = SolcFacts::expressionAs<FunctionCallOptions>(&site.call->expression()))
			for (size_t i = 0; i < options->names().size(); ++i)
				if (*options->names()[i] == "value")
				{
					auto const value = SolcConstFold::integerValue(*options->options()[i]);
					if (value && *value >= 0 && *value <= solidity::bigint(std::numeric_limits<uint64_t>::max()))
						funding = add(std::move(funding), u64(static_cast<uint64_t>(*value)));
					else
						_uncounted.push_back("the value " + _child.name() + " sends to " + created);
				}
	}
	_creating.erase(_child.id());
	return funding;
}

void SolNewExpression::emitChildFunding(std::shared_ptr<awst::Expression> const& _createdAppId,
	std::shared_ptr<awst::Expression> _amount)
{
	// A call value is never part of it: `{value: v}` needs a payable constructor, so the child has __postInit and v
	// travels in the [pay(v), __postInit] group. [pay, create, postInit] is impossible: the child's id is unknown
	// until it is created.
	auto fundCreate = buildNativePayment(m_ctx.typeMapper, m_ctx.preEffects(),
		awst::makeAsApplication(_createdAppId, m_loc), std::move(_amount), m_loc);
	m_ctx.preEffects().push_back(awst::makeSubmitStatement({std::move(fundCreate)}, m_loc));
}

void SolNewExpression::emitChildPostInit(
	std::shared_ptr<awst::Expression> postAppId,
	std::shared_ptr<awst::Expression> argsTuple,
	std::shared_ptr<awst::Expression> callValue,
	bool constructorReadsValue)
{
	// The payment carries msg.value to __postInit (it reads the group's
	// previous transaction); a constructor that never looks needs none.
	std::shared_ptr<awst::Expression> payTxn;
	if (callValue || constructorReadsValue)
		payTxn = buildNativePayment(m_ctx.typeMapper, m_ctx.preEffects(),
			awst::makeAsApplication(postAppId, m_loc), callValue ? std::move(callValue) : awst::makeZero(m_loc), m_loc);

	// AppCall __postInit(args)
	auto postCall = ApplicationCall::callFields(m_ctx.typeMapper,
		awst::makeOnCompletionConstant(awst::OnCompletionAction::NoOp, m_loc), m_loc);
	postCall->fields["ApplicationID"] = std::move(postAppId);
	postCall->fields["ApplicationArgs"] = std::move(argsTuple);

	// --reentrant-calls: the constructor may call back into this contract. As at any call-out
	// (ApplicationCall::submit), such a call runs in this contract's next frame, which holds the escrow meanwhile
	// and is merged when the constructor has returned.
	auto& types = m_ctx.typeMapper;
	auto& out = m_ctx.preEffects();
	std::shared_ptr<awst::Expression> frame, escrowLent;
	if (types.profile().reentrantCalls && types.program().delegatable)
	{
		frame = ReentryOverlay::beginCallOut(types, m_loc, out);
		escrowLent = ReentryOverlay::lendEscrow(types, frame, *postCall,
			dynamic_cast<awst::CreateInnerTransaction*>(payTxn.get()), m_loc, out);
	}

	// Group: PaymentTxn must be visible to __postInit's msg.value.
	std::vector<std::shared_ptr<awst::Expression>> postGroup;
	if (payTxn) postGroup.push_back(std::move(payTxn));
	postGroup.push_back(std::move(postCall));
	out.push_back(awst::makeSubmitStatement(std::move(postGroup), m_loc));
	if (frame)
	{
		ReentryOverlay::reclaimEscrow(types, std::move(escrowLent), m_loc, out);
		ReentryOverlay::endCallOut(types, std::move(frame), m_loc, out);
	}
}


} // namespace puyasol::builder
