/// @file AsaIntrinsics.cpp
/// AVM stdlib library intercept: lowers the ordinary Solidity declarations in
/// `libs/AVM.sol` to AVM-native AWST.

#include "builder/calls/AsaIntrinsics.h"
#include "builder/avm/BuildArtifacts.h"
#include "builder/types/ApplicationTarget.h"
#include "builder/avm/ExecutionContext.h"
#include "builder/avm/EvmFeaturePolicy.h"
#include "builder/types/TypeMapper.h"
#include "builder/types/TypeCoercion.h"
#include "builder/calls/CallOperands.h"
#include "builder/solc/SourceAnalysis.h"
#include "builder/solc/SolcTypes.h"
#include "Logger.h"
// Uses solc AST/Type definitions directly; the hub headers only
// forward-declare them now.
#include <libsolidity/ast/AST.h>
#include <libsolidity/ast/Types.h>

#include <map>
#include <string_view>

namespace puyasol::builder
{

using namespace solidity::frontend;

enum class IntrinsicKind { Create, Itxn, OptIn, Balance, Transfer,
	AssetParam, Crypto, Scratch, Txn, Global, Gtxn, Opcode };
struct Intrinsic
{
	char const* library;
	char const* signature;
	IntrinsicKind kind;
	char const* opcode = nullptr;
	awst::WType const* (*result)() = nullptr;
	char const* immediate = nullptr;
	/// Itxn, OptIn: the inner transaction's TypeEnum and the field each argument fills, in order.
	int txnType = 0;
	std::vector<char const*> fields = {};
};

namespace
{

/// `global CurrentApplicationAddress` as account-typed expr.
std::shared_ptr<awst::Expression> currentAppAddress(ContractContext& _ctx, awst::SourceLocation const& _loc)
{
	return ExecutionContext::appAddress(_ctx.typeMapper.program(), awst::WType::accountType(), _loc);
}

/// The AVM account an address argument names, as a payment to it reaches it:
/// an application's address is its escrow, an xchain identity its A(E).
std::shared_ptr<awst::Expression> account(
	ContractContext& _ctx, std::shared_ptr<awst::Expression> _address, awst::SourceLocation const& _loc)
{
	return ApplicationTarget::account(_ctx.typeMapper, std::move(_address),
		"account application does not exist", _loc);
}

/// `asset_params_get <field>`, returning field 0 only.
/// _firstType: uint64 for numeric fields, bytes for string fields.
std::shared_ptr<awst::Expression> assetParamFirst(
	std::string _field,
	std::shared_ptr<awst::Expression> _assetId,
	awst::WType const* _firstType,
	awst::SourceLocation const& _loc)
{
	auto paramsGet = awst::makeIntrinsicCall(
		"asset_params_get", awst::withFlag(_firstType), _loc, {std::move(_field)}, {std::move(_assetId)});
	return awst::makeTupleItem(std::move(paramsGet), 0, _firstType, _loc);
}

/// Build one `_txnType` inner transaction (TypeEnum + zero Fee preset, `_fill`
/// sets the rest) and submit it as a pre-effect.
template <typename Fill>
void submitItxn(
	ContractContext& _ctx, int _txnType, awst::SourceLocation const& _loc, Fill&& _fill)
{
	auto create = awst::makeInnerTxnFields(_txnType, _loc);
	ExecutionContext::setSender(_ctx.typeMapper, *create, _loc);
	_fill(*create);
	_ctx.preEffects().push_back(awst::makeSubmitStatement({std::move(create)}, _loc));
}

std::shared_ptr<awst::Expression> handleAsaCreate(
	ContractContext& _ctx,
	std::vector<std::shared_ptr<awst::Expression>>& _args,
	awst::SourceLocation const& _loc)
{
	// (total, decimals, name, symbol[, default_frozen]); without default_frozen, unfrozen.
	_args[2] = awst::makeAsBytesIfNeeded(std::move(_args[2]), _loc);
	_args[3] = awst::makeAsBytesIfNeeded(std::move(_args[3]), _loc);
	submitItxn(_ctx, 3, _loc, [&](awst::CreateInnerTransaction& create) {
		char const* const names[] = {"ConfigAssetTotal", "ConfigAssetDecimals", "ConfigAssetName", "ConfigAssetUnitName"};
		for (size_t i = 0; i < 4; ++i)
			create.fields[names[i]] = std::move(_args[i]);
		for (char const* role: {"ConfigAssetManager", "ConfigAssetReserve", "ConfigAssetClawback", "ConfigAssetFreeze"})
			create.fields[role] = currentAppAddress(_ctx, _loc);
		if (_args.size() == 5 && _args[4])
			create.fields["ConfigAssetDefaultFrozen"] = std::move(_args[4]);
	});

	// Stash CreatedAssetID in a temp — subsequent itxn submissions clobber itxn fields.
	return awst::makePinned(_ctx.preEffects(), "__new_asa_id_", "AsaIntrinsics.s_counter",
		awst::makeItxn("CreatedAssetID", awst::WType::uint64Type(), _loc), _loc);
}

std::shared_ptr<awst::Expression> handleAsaBalance(
	ContractContext& _ctx,
	std::vector<std::shared_ptr<awst::Expression>>& _args,
	awst::SourceLocation const& _loc)
{

	auto holder = account(_ctx, std::move(_args[0]), _loc);
	auto assetId = std::move(_args[1]);

	auto holdingGet = awst::makeIntrinsicCall("asset_holding_get", awst::withFlag(awst::WType::uint64Type()), _loc,
		{std::string("AssetBalance")}, {std::move(holder), std::move(assetId)});

	return awst::makeTupleItem(std::move(holdingGet), 0, awst::WType::uint64Type(), _loc);
}

std::shared_ptr<awst::Expression> handleAsaTransfer(
	ContractContext& _ctx,
	std::vector<std::shared_ptr<awst::Expression>>& _args,
	awst::SourceLocation const& _loc)
{

	// Read again below for the clawback role.
	auto assetId = awst::makePinned(_ctx.preEffects(), "__asa_xfer_id_", "AsaIntrinsics.transfer",
		std::move(_args[0]), _loc);
	bool const fromSelf = ExecutionContext::isAppAddress(_args[1].get());
	auto from = awst::makeEvalOnce(fromSelf ? currentAppAddress(_ctx, _loc) : account(_ctx, std::move(_args[1]), _loc), _loc);
	auto to = account(_ctx, std::move(_args[2]), _loc);
	auto amount = std::move(_args[3]);

	submitItxn(_ctx, 4, _loc, [&](awst::CreateInnerTransaction& create) {
		create.fields["XferAsset"] = assetId;
		// Any AssetSender makes a clawback, which needs this contract to be
		// the clawback. From this contract without that role: a plain send.
		auto notClawback = awst::makeBytesComparison(
			assetParamFirst("AssetClawback", assetId, awst::WType::accountType(), _loc),
			awst::EqualityComparison::Ne, currentAppAddress(_ctx, _loc), _loc);
		auto plainSend = fromSelf ? std::shared_ptr<awst::Expression>(std::move(notClawback))
			: awst::makeBoolBinOp(awst::makeBytesComparison(from, awst::EqualityComparison::Eq,
				currentAppAddress(_ctx, _loc), _loc), awst::BinaryBooleanOperator::And, std::move(notClawback), _loc);
		create.fields["AssetSender"] = awst::makeConditional(std::move(plainSend),
			awst::makeGlobal(std::string("ZeroAddress"), awst::WType::accountType(), _loc), from,
			awst::WType::accountType(), _loc);
		create.fields["AssetReceiver"] = std::move(to);
		create.fields["AssetAmount"] = std::move(amount);
	});

	return awst::makeVoidConstant(_loc);
}

/// An asset operation that is one inner transaction: each argument fills the field the table names for it, an
/// address as the account it names. Destroy is an acfg that names the asset and no other field; an opt-in is an
/// axfer of 0 units to this application.
std::shared_ptr<awst::Expression> handleAsaItxn(
	ContractContext& _ctx, Intrinsic const& _intrinsic, FunctionDefinition const& _function,
	std::vector<std::shared_ptr<awst::Expression>>& _args, awst::SourceLocation const& _loc)
{
	for (size_t i = 0; i < _args.size(); ++i)
		if (typeAs<AddressType>(_function.parameters()[i]->type()->interfaceType(false).get()))
			_args[i] = account(_ctx, std::move(_args[i]), _loc);
	submitItxn(_ctx, _intrinsic.txnType, _loc, [&](awst::CreateInnerTransaction& create) {
		for (size_t i = 0; i < _args.size(); ++i)
			create.fields[_intrinsic.fields[i]] = std::move(_args[i]);
		if (_intrinsic.kind == IntrinsicKind::OptIn)
		{
			create.fields["AssetReceiver"] = currentAppAddress(_ctx, _loc);
			create.fields["AssetAmount"] = awst::makeZero(_loc);
		}
	});
	return awst::makeVoidConstant(_loc);
}

} // namespace

// The declaration allowlist and backend operation live together. Solidity
// arity and surface types come from the validated solc declaration, not a
// second hand-maintained dispatch table.
Intrinsic const* AsaIntrinsics::descriptor(FunctionDefinition const& function, bool anyUnit)
{
	auto const* owner = function.annotation().contract;
	if (!owner || !owner->isLibrary() || (!anyUnit && function.sourceUnitName() != "libs/AVM.sol")
		|| function.visibility() != Visibility::Internal) return nullptr;
	static Intrinsic const intrinsics[] = {
		{"Asset", "create(uint64,uint8,string,string):uint64:nonpayable", IntrinsicKind::Create},
		{"Asset", "create(uint64,uint8,string,string,bool):uint64:nonpayable", IntrinsicKind::Create},
		{.library = "Asset", .signature = "destroy(uint64)::nonpayable", .kind = IntrinsicKind::Itxn, .txnType = 3,
			.fields = {"ConfigAsset"}},
		{.library = "Asset", .signature = "optIn(uint64)::nonpayable", .kind = IntrinsicKind::OptIn, .txnType = 4,
			.fields = {"XferAsset"}},
		{.library = "Asset", .signature = "freeze(uint64,address,bool)::nonpayable", .kind = IntrinsicKind::Itxn, .txnType = 5,
			.fields = {"FreezeAsset", "FreezeAssetAccount", "FreezeAssetFrozen"}},
		{"Asset", "transfer(uint64,address,address,uint64)::nonpayable", IntrinsicKind::Transfer},
		{"Asset", "balance(address,uint64):uint64:view", IntrinsicKind::Balance},
		{"Asset", "totalSupply(uint64):uint64:view", IntrinsicKind::AssetParam, "AssetTotal", &awst::WType::uint64Type},
		{"Asset", "decimals(uint64):uint8:view", IntrinsicKind::AssetParam, "AssetDecimals", &awst::WType::uint64Type},
		{"Asset", "unitName(uint64):string:view", IntrinsicKind::AssetParam, "AssetUnitName", &awst::WType::bytesType},
		{"Asset", "name(uint64):string:view", IntrinsicKind::AssetParam, "AssetName", &awst::WType::bytesType},
		{"Crypto", "sha512_256(bytes):bytes32:pure", IntrinsicKind::Crypto, "sha512_256", &awst::WType::bytesType},
		{"Crypto", "sha3_256(bytes):bytes32:pure", IntrinsicKind::Crypto, "sha3_256", &awst::WType::bytesType},
		{"Crypto", "ed25519VerifyBare(bytes,bytes,bytes):bool:pure", IntrinsicKind::Crypto, "ed25519verify_bare", &awst::WType::boolType},
		{"Crypto", "falconVerify(bytes,bytes,bytes):bool:pure", IntrinsicKind::Crypto, "falcon_verify", &awst::WType::boolType},
		{"Crypto", "vrfVerify(bytes,bytes,bytes):bytes,bool:pure", IntrinsicKind::Crypto, "vrf_verify", nullptr, "VrfAlgorand"},
		{"Group", "size():uint64:view", IntrinsicKind::Global, "GroupSize", &awst::WType::uint64Type},
		{"Group", "txnSender(uint64):address:view", IntrinsicKind::Gtxn, "Sender", &awst::WType::accountType},
		{"Group", "txnReceiver(uint64):address:view", IntrinsicKind::Gtxn, "Receiver", &awst::WType::accountType},
		{"Group", "txnAmount(uint64):uint64:view", IntrinsicKind::Gtxn, "Amount", &awst::WType::uint64Type},
		{"Group", "txnAssetReceiver(uint64):address:view", IntrinsicKind::Gtxn, "AssetReceiver", &awst::WType::accountType},
		{"Group", "txnAssetAmount(uint64):uint64:view", IntrinsicKind::Gtxn, "AssetAmount", &awst::WType::uint64Type},
		{"Group", "txnAssetId(uint64):uint64:view", IntrinsicKind::Gtxn, "XferAsset", &awst::WType::uint64Type},
		{"Group", "txnApplicationId(uint64):uint64:view", IntrinsicKind::Gtxn, "ApplicationID", &awst::WType::uint64Type},
		{"Group", "txnFee(uint64):uint64:view", IntrinsicKind::Gtxn, "Fee", &awst::WType::uint64Type},
		{"Group", "txnTypeEnum(uint64):uint64:view", IntrinsicKind::Gtxn, "TypeEnum", &awst::WType::uint64Type},
		{"Group", "txnRekeyTo(uint64):address:view", IntrinsicKind::Gtxn, "RekeyTo", &awst::WType::accountType},
		{"Group", "txnCloseRemainderTo(uint64):address:view", IntrinsicKind::Gtxn, "CloseRemainderTo", &awst::WType::accountType},
		{"Group", "txnAssetCloseTo(uint64):address:view", IntrinsicKind::Gtxn, "AssetCloseTo", &awst::WType::accountType},
		{"Txn", "sender():address:view", IntrinsicKind::Txn, "Sender", &awst::WType::accountType},
		{"Txn", "fee():uint64:view", IntrinsicKind::Txn, "Fee", &awst::WType::uint64Type},
		{"Txn", "firstValid():uint64:view", IntrinsicKind::Txn, "FirstValid", &awst::WType::uint64Type},
		{"Txn", "lastValid():uint64:view", IntrinsicKind::Txn, "LastValid", &awst::WType::uint64Type},
		{"Txn", "note():bytes:view", IntrinsicKind::Txn, "Note", &awst::WType::bytesType},
		{"Txn", "lease():bytes32:view", IntrinsicKind::Txn, "Lease", &awst::WType::bytesType},
		{"Txn", "typeEnum():uint64:view", IntrinsicKind::Txn, "TypeEnum", &awst::WType::uint64Type},
		{"Txn", "groupIndex():uint64:view", IntrinsicKind::Txn, "GroupIndex", &awst::WType::uint64Type},
		{"Txn", "id():bytes32:view", IntrinsicKind::Txn, "TxID", &awst::WType::bytesType},
		{"Txn", "rekeyTo():address:view", IntrinsicKind::Txn, "RekeyTo", &awst::WType::accountType},
		{"Txn", "closeRemainderTo():address:view", IntrinsicKind::Txn, "CloseRemainderTo", &awst::WType::accountType},
		{"Txn", "assetCloseTo():address:view", IntrinsicKind::Txn, "AssetCloseTo", &awst::WType::accountType},
		{"Txn", "applicationId():uint64:view", IntrinsicKind::Txn, "ApplicationID", &awst::WType::uint64Type},
		{"Txn", "onCompletion():uint64:view", IntrinsicKind::Txn, "OnCompletion", &awst::WType::uint64Type},
		{"Txn", "numAppArgs():uint64:view", IntrinsicKind::Txn, "NumAppArgs", &awst::WType::uint64Type},
		{"Txn", "appArg(uint64):bytes:view", IntrinsicKind::Opcode, "txnas", &awst::WType::bytesType, "ApplicationArgs"},
		{"Global", "currentApplicationId():uint64:view", IntrinsicKind::Global, "CurrentApplicationID", &awst::WType::uint64Type},
		{"Global", "currentApplicationAddress():address:view", IntrinsicKind::Global, "CurrentApplicationAddress", &awst::WType::accountType},
		{"Global", "creatorAddress():address:view", IntrinsicKind::Global, "CreatorAddress", &awst::WType::accountType},
		{"Global", "groupId():bytes32:view", IntrinsicKind::Global, "GroupID", &awst::WType::bytesType},
		{"Global", "latestTimestamp():uint64:view", IntrinsicKind::Global, "LatestTimestamp", &awst::WType::uint64Type},
		{"Global", "round():uint64:view", IntrinsicKind::Global, "Round", &awst::WType::uint64Type},
		{"Global", "opcodeBudget():uint64:view", IntrinsicKind::Global, "OpcodeBudget", &awst::WType::uint64Type},
		{"Global", "callerApplicationId():uint64:view", IntrinsicKind::Global, "CallerApplicationID", &awst::WType::uint64Type},
		{"Account", "minBalance(address):uint64:view", IntrinsicKind::Opcode, "min_balance", &awst::WType::uint64Type},
		{"Account", "balance(address):uint64:view", IntrinsicKind::Opcode, "balance", &awst::WType::uint64Type},
		{"Bits", "bitLength(uint256):uint64:pure", IntrinsicKind::Opcode, "bitlen", &awst::WType::uint64Type},
		{"IntMath", "sqrt(uint256):uint256:pure", IntrinsicKind::Opcode, "bsqrt", &awst::WType::biguintType},
		{"IntMath", "sqrt64(uint64):uint64:pure", IntrinsicKind::Opcode, "sqrt", &awst::WType::uint64Type},
		{"Scratch", "store(uint64,uint64)::nonpayable", IntrinsicKind::Scratch, "stores", &awst::WType::voidType},
		{"Scratch", "loadSelf(uint64):uint64:view", IntrinsicKind::Scratch, "loads", &awst::WType::uint64Type},
		{"Scratch", "load(uint64,uint64):uint64:view", IntrinsicKind::Scratch, "gloadss", &awst::WType::uint64Type},
		{"Scratch", "storeBytes(uint64,bytes)::nonpayable", IntrinsicKind::Scratch, "stores", &awst::WType::voidType},
		{"Scratch", "loadBytesSelf(uint64):bytes:view", IntrinsicKind::Scratch, "loads", &awst::WType::bytesType},
		{"Scratch", "loadBytes(uint64,uint64):bytes:view", IntrinsicKind::Scratch, "gloadss", &awst::WType::bytesType},
	};
	auto const* type = function.functionType(true);
	if (!type || !type->interfaceFunctionType()) return nullptr;
	std::string signature = type->externalSignature() + ":";
	for (auto const* result: type->returnParameterTypes())
	{
		auto const* external = result->interfaceType(false).get();
		if (!external) return nullptr;
		if (signature.back() != ':') signature += ',';
		signature += external->signatureInExternalFunction(false);
	}
	signature += ":" + stateMutabilityToString(function.stateMutability());
	for (auto const& intrinsic: intrinsics)
		if (owner->name() == intrinsic.library && signature == intrinsic.signature) return &intrinsic;
	return nullptr;
}

bool AsaIntrinsics::writesScratch(Intrinsic const& intrinsic)
{
	return intrinsic.kind == IntrinsicKind::Scratch && std::string_view(intrinsic.opcode) == "stores";
}

bool AsaIntrinsics::accessesScratch(Intrinsic const& intrinsic)
{
	return intrinsic.kind == IntrinsicKind::Scratch;
}

std::optional<std::shared_ptr<awst::Expression>> AsaIntrinsics::tryHandleCall(
	ContractContext& _ctx,
	FunctionDefinition const& _function,
	FunctionCall const& _call,
	awst::SourceLocation const& _loc)
{
	auto const* function = &_function;
	auto const& known = _ctx.typeMapper.analysis().avmIntrinsics;
	auto found = known.find(function->id());
	if (found == known.end())
		return std::nullopt;
	auto const* intrinsic = found->second;
	auto args = CallOperands::buildParameters(_ctx, _call, _loc);

	solAssert(args.size() == function->parameters().size(), "an AVM library call's argument count differs from its parameter count");
	using K = IntrinsicKind;
	// Under --contract-abi evm an address is a 160-bit identity. The caller and this application have one
	// (msg.sender and address(this)); any other account a transaction field names has none, and is not cut to fit.
	bool const evmAddresses = _ctx.typeMapper.profile().addressWidth() == AddressWidth::Evm160;
	if (evmAddresses && intrinsic->result == &awst::WType::accountType)
	{
		std::string const field = intrinsic->opcode;
		if (intrinsic->kind == K::Txn && field == "Sender") return buildMessageSender(_ctx.typeMapper, _loc);
		if (intrinsic->kind == K::Global && field == "CurrentApplicationAddress")
			return ExecutionContext::thisAddress(_ctx.typeMapper.program(), awst::WType::accountType(), _loc);
		Logger::instance().error(std::string(intrinsic->library) + "." + _function.name()
			+ "() returns an Algorand account, which has no 160-bit address under --contract-abi evm; "
			"use msg.sender for the caller and address(this) for this application", _loc);
		return std::shared_ptr<awst::Expression>(awst::makeGlobal("ZeroAddress", awst::WType::accountType(), _loc));
	}
	// AVM.sol Scratch takes runtime slot numbers: keep the group-scratch
	// range reserved in programs that use it.
	if (intrinsic->kind == K::Scratch)
	{
		auto const scratch = _ctx.typeMapper.scratchLayout();
		for (int slot = scratch.flashFirst(); slot <= scratch.flashLast(); ++slot)
			_ctx.typeMapper.artifacts().noteScratchUse(slot);
	}
	// A program that runs as a delegate copy runs inside an inner application call: the transaction, its group
	// and the group's scratch it reads are those of that inner call, not the caller's.
	auto const warnInCopy = [&] {
		if (_ctx.typeMapper.program().runsAsCopy())
			Logger::instance().warning(std::string(intrinsic->library) + "." + _function.name()
				+ "() in a program that runs as a delegate copy reads the inner call that runs the copy, not the "
				"caller's transaction: use it only if that is the value you mean", _loc);
	};
	std::string const opcode = intrinsic->opcode ? intrinsic->opcode : "";
	if (intrinsic->kind == K::Gtxn || (intrinsic->kind == K::Global && (opcode == "GroupSize" || opcode == "GroupID"))
		|| (intrinsic->kind == K::Opcode && opcode == "txnas") || (intrinsic->kind == K::Scratch && opcode == "gloadss"))
		warnInCopy();
	switch (intrinsic->kind)
	{
	case K::Create: return handleAsaCreate(_ctx, args, _loc);
	case K::Itxn:
	case K::OptIn: return handleAsaItxn(_ctx, *intrinsic, *function, args, _loc);
	case K::Balance: return handleAsaBalance(_ctx, args, _loc);
	case K::Transfer: return handleAsaTransfer(_ctx, args, _loc);
	case K::Txn:
	{
		// In a delegate copy the sender and the application follow the delegate context; the validity window and the
		// type are the caller's too (inner calls inherit the window and are always application calls).
		auto const& program = _ctx.typeMapper.program();
		std::string const field = intrinsic->opcode;
		if (field == "Sender") return ExecutionContext::sender(program, _loc);
		if (field == "ApplicationID") return ExecutionContext::transactionAppId(program, _loc);
		if (field != "FirstValid" && field != "LastValid" && field != "TypeEnum") warnInCopy();
		return std::shared_ptr<awst::Expression>(awst::makeTxn(intrinsic->opcode, intrinsic->result(), _loc));
	}
	case K::Global:
	{
		// The executing identity follows the delegate context (ExecutionContext).
		auto const& program = _ctx.typeMapper.program();
		std::string const field = intrinsic->opcode;
		if (field == "CurrentApplicationID") return ExecutionContext::appId(program, _loc);
		if (field == "CurrentApplicationAddress")
			return ExecutionContext::appAddress(program, intrinsic->result(), _loc);
		if (field == "CallerApplicationID") return ExecutionContext::callerAppId(program, _loc);
		return std::shared_ptr<awst::Expression>(awst::makeGlobal(intrinsic->opcode, intrinsic->result(), _loc));
	}
	case K::Gtxn:
		return std::shared_ptr<awst::Expression>(awst::makeGtxns(intrinsic->opcode,
			TypeCoercion::coerceScalar(std::move(args[0]), awst::WType::uint64Type(), _loc),
			intrinsic->result(), _loc));
	case K::AssetParam:
	{
		auto value = assetParamFirst(intrinsic->opcode, std::move(args[0]), intrinsic->result(), _loc);
		auto const* target = _ctx.typeMapper.map(function->returnParameters().front()->type());
		if (target == awst::WType::stringType())
			return std::shared_ptr<awst::Expression>(awst::makeReinterpretCast(std::move(value), target, _loc));
		return TypeCoercion::coerceScalar(std::move(value), target, _loc);
	}
	default: break;
	}
	auto const* resultType = intrinsic->result ? intrinsic->result() : awst::withFlag(awst::WType::bytesType());
	auto call = awst::makeIntrinsicCall(intrinsic->opcode, resultType, _loc);
	if (intrinsic->immediate) call->immediates = {std::string(intrinsic->immediate)};
	for (size_t i = 0; i < args.size(); ++i)
	{
		auto value = std::move(args[i]);
		if (intrinsic->kind == K::Crypto) value = awst::makeAsBytesIfNeeded(std::move(value), _loc);
		else if (value->wtype == awst::WType::accountType()) value = account(_ctx, std::move(value), _loc);
		else if (intrinsic->kind == K::Scratch
			&& function->parameters()[i]->type()->isValueType())
			value = TypeCoercion::coerceScalar(std::move(value), awst::WType::uint64Type(), _loc);
		call->stackArgs.push_back(std::move(value));
	}
	return std::shared_ptr<awst::Expression>(std::move(call));
}

} // namespace puyasol::builder
