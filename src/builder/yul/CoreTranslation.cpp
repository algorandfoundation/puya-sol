/// @file CoreTranslation.cpp
/// Core expression translation: dispatch, literals, identifiers, function calls.

#include "builder/solc/SourceAnalysis.h"
#include "builder/avm/ExecutionContext.h"
#include "builder/types/CalldataLocals.h"
#include "builder/storage/slot/SlotHandleAccess.h"
#include "builder/yul/AssemblyBuilder.h"
#include "builder/avm/BigUIntMathHelpers.h"
#include "builder/avm/BuildArtifacts.h"
#include "builder/abi/ByteSlice.h"
#include "builder/solc/SolcFacts.h"
#include "builder/solc/PreparedAssembly.h"
#include "builder/types/ApplicationTarget.h"
#include "builder/calls/ApplicationCall.h"
#include "builder/avm/AppCodeSizeLowering.h"
#include "builder/avm/EvmFeaturePolicy.h"
#include "builder/types/FunctionPointerKind.h"
#include "builder/solc/SolcTypes.h"
#include "Logger.h"
#include "awst/NameGen.h"

#include <stdexcept>
#include <string_view>
#include <unordered_map>
#include <variant>
// yul nodes BY VALUE (the AST aliases are std::variant, which needs
// complete types). Kept out of AssemblyBuilder.h so only the TUs that
// actually instantiate them pay the ~223k lines.
#include <libyul/AST.h>
#include <libyul/Dialect.h>
// solc AST nodes used completely (dynamic_cast / member access); the hub
// headers only forward-declare them.
#include <libsolidity/ast/AST.h>

namespace puyasol::builder
{

std::shared_ptr<awst::Expression> AssemblyBuilder::buildExpression(
	solidity::yul::Expression const& _expr
)
{
	if (auto const* call = std::get_if<solidity::yul::FunctionCall>(&_expr))
		return buildFunctionCall(*call);
	if (auto const* identifier = std::get_if<solidity::yul::Identifier>(&_expr))
		return buildIdentifier(*identifier);
	return buildLiteral(std::get<solidity::yul::Literal>(_expr));
}

std::shared_ptr<awst::Expression> AssemblyBuilder::buildLiteral(
	solidity::yul::Literal const& _lit
)
{
	auto loc = makeLoc(_lit.debugData);

	if (_lit.kind == solidity::yul::LiteralKind::Boolean)
		return awst::makeBoolConstant(_lit.value.value() != 0, loc);
	// Solc already parsed and aligned every word literal, including strings.
	return awst::makeBiguintConstant(_lit.value.value().str(), loc);
}

std::string AssemblyBuilder::externalRefAwstName(
	solidity::frontend::InlineAssemblyAnnotation::ExternalIdentifierInfo const& _info,
	std::string const& _bareName,
	std::function<std::string(solidity::frontend::VariableDeclaration const&)> const& _declName)
{
	auto const* vd = dynamic_cast<solidity::frontend::VariableDeclaration const*>(_info.declaration);
	// Value refs, function members and calldata coordinates share the
	// declaration-based local name. Storage coordinates retain their route keys.
	bool const eligible = vd && _declName && !vd->isStateVariable() && !vd->isConstant()
		&& (_info.suffix.empty() || _info.suffix == "selector" || _info.suffix == "address"
			|| (vd->referenceLocation() == solidity::frontend::VariableDeclaration::Location::CallData
				&& (_info.suffix == "offset" || _info.suffix == "length")));
	if (!eligible)
		return _bareName;
	return _declName(*vd) + (_info.suffix.empty() ? "" : "." + _info.suffix);
}

std::string AssemblyBuilder::resolveVarRef(solidity::yul::Identifier const& _id) const
{
	// solc lists every outer-var Yul reference in externalReferences (yul id →
	// {decl, suffix}); name it via the shared decl path (bindings.declName = awstVarName).
	// Yul-internal ids (let-locals, Yul-fn params — not in the map) keep their name.
	auto it = m_context->assembly->externalReferences.find(&_id);
	if (it == m_context->assembly->externalReferences.end())
		return _id.name.str(); // Yul-internal id (let-local or user-fn param/return)
	return externalRefAwstName(it->second, _id.name.str(), m_context->bindings.declName);
}

awst::WType const* AssemblyBuilder::functionPointerLocal(std::string const& _name) const
{
	auto it = m_frame.locals.find(_name);
	auto const* bytes = it == m_frame.locals.end() ? nullptr : wtypeAs<awst::BytesWType>(it->second);
	return bytes && bytes->length().has_value()
			&& static_cast<size_t>(*bytes->length()) == externalFunctionPointerWidth(m_typeMapper.profile())
		? it->second : nullptr;
}

bool AssemblyBuilder::builtinClobbersMemory(solidity::yul::FunctionName const& name) const
{
	auto const* builtin = std::get_if<solidity::yul::BuiltinName>(&name);
	if (!builtin) return false;
	auto const& facts = m_context->assembly->dialect->builtin(builtin->handle);
	// mstore maintains precise per-offset facts; every other writer invalidates.
	return facts.name != "mstore" && facts.sideEffects.memory == solidity::yul::SideEffects::Write;
}

std::shared_ptr<awst::Expression> AssemblyBuilder::buildIdentifier(
	solidity::yul::Identifier const& _id
)
{
	auto loc = makeLoc(_id.debugData);
	// resolveVarRef remaps outer-var refs to the mangled AWST name up front, so every
	// downstream lookup (m_frame.locals, m_frame.arenaOffsetVars, the dotPos split) uses that key.
	std::string name = resolveVarRef(_id);

	// Solidity `constant`s and storage `.slot`/`.offset` coordinates (SolInlineAssembly).
	if (auto constIt = m_context->bindings.constants.find(name); constIt != m_context->bindings.constants.end())
		return awst::makeIntegerConstant(constIt->second, loc, awst::WType::biguintType());

	// Handle .offset / .length suffix on calldata parameter references
	// e.g., proofPayload.offset → calldata byte offset of proofPayload
	auto dotPos = name.rfind('.');
	if (dotPos != std::string::npos)
	{
		std::string suffix = name.substr(dotPos + 1);
		std::string baseName = name.substr(0, dotPos);
		if (m_frame.useSyntheticCalldata && m_frame.calldataPointerNames.contains(baseName)
			&& (suffix == "offset" || suffix == "length"))
			return suffix == "offset" ? CalldataLocals::offset(baseName, loc, false)
				: CalldataLocals::length(baseName, loc, false);
		// solc allows `.length`, and `.offset` off storage, only on a dynamic calldata array (answered
		// above); a storage `.offset` is one of the constants.
		solAssert(suffix != "offset" && suffix != "length", "calldata coordinate outside a calldata frame: " + name);

		if (suffix == "slot")
		{
			// Struct-storage-ref local modeled as a biguint slot handle: `ptr.slot`
			// is the handle itself (see SolInlineAssembly::structRefSlotLocals).
			auto srit = m_context->bindings.structRefSlotLocals.find(name);
			if (srit != m_context->bindings.structRefSlotLocals.end())
			{
				auto handle = awst::makeVarExpression(srit->second, awst::WType::biguintType(), loc);
				// Handles do not wrap: EVM's slot is the handle mod 2^256.
				auto slot = wrapMod256(handle, loc);
				m_frame.slotHandles[slot.get()] = {slot, handle};
				return slot;
			}
		}
		else if (suffix == "selector" || suffix == "address")
		{
			// External pointers hold app ID at [0,8) and selector at [8,12).
			// SolInlineAssembly records the pointer type under the dotted name;
			// read the unsuffixed local and extract a right-aligned integer.
			if (auto const* pointerType = functionPointerLocal(name))
				return awst::makeIntrinsicCall(
					suffix == "selector" ? "extract_uint32" : "extract_uint64", awst::WType::uint64Type(), loc,
					{awst::makeAsBytes(awst::makeVarExpression(baseName, pointerType, loc), loc),
						awst::makeIntegerConstant(suffix == "selector" ? "8" : "0", loc)});
		}
	}

	if (auto constant = m_frame.localConstants.find(name); constant != m_frame.localConstants.end())
		return awst::makeBiguintConstant(constant->second, loc);

	// Bare STATIC calldata pointer (struct / fixed array): its Yul value is the
	// byte offset of its data in __cd_blob — the mutable __cd_off_<name> local
	// (seeded from the constant head position, reassignable via `s := V`).
	if (m_frame.useSyntheticCalldata && m_frame.calldataStaticPtrNames.count(name))
		return CalldataLocals::offset(name, loc, false);

	// Arena-backed memory aggregate: a bare reference is its Yul memory pointer
	// (the uint64 base offset into the multi-slot arena), NOT the aggregate value.
	auto boIt = m_frame.arenaOffsetVars.find(name);
	if (boIt != m_frame.arenaOffsetVars.end())
		return awst::makeVarExpression(boIt->second, awst::WType::uint64Type(), loc);

	// Raw words survive assembly blocks; Solidity reads clean a separate value.
	if (auto shadowed = m_frame.wordShadow.find(name); shadowed != m_frame.wordShadow.end())
		return awst::makeVarExpression(shadowed->second, awst::WType::biguintType(), loc);

	auto it = m_frame.locals.find(name);
	// Default: all assembly vars are uint256
	auto const* wtype = (it != m_frame.locals.end()) ? it->second : awst::WType::biguintType();
	// Narrower bytesN locals are shadowed as raw words at the boundary.
	return awst::makeVarExpression(name, wtype, loc);
}

// ─── Function call translation ──────────────────────────────────────────────

std::vector<std::shared_ptr<awst::Expression>> AssemblyBuilder::buildCallOperands(
	solidity::yul::FunctionCall const& _call,
	std::vector<std::shared_ptr<awst::Statement>>& _out, bool _gasOperandIgnored)
{
	// Solc validates source calls before translation. Keep one invariant check
	// for synthesized calls, using that same dialect's arity rather than a second table.
	if (auto const* builtin = std::get_if<solidity::yul::BuiltinName>(&_call.functionName))
		if (_call.arguments.size() != m_context->assembly->dialect->builtin(builtin->handle).numParameters)
			throw std::logic_error("Yul call disagrees with solc builtin arity");
	// Evaluate right-to-left, capturing reads before a later operand can
	// change their state. Only solc-proven movable expressions stay deferred.
	auto const loc = makeLoc(_call.debugData);
	std::vector<std::shared_ptr<awst::Expression>> args(_call.arguments.size());
	auto const& dialect = *m_context->assembly->dialect;
	// `gas()` inside a precompile's gas operand reads nothing the call observes; in its other operands it does.
	auto const outerGasUnobserved = m_frame.gasUnobserved;
	for (size_t i = args.size(); i-- > 0;)
	{
		if (_gasOperandIgnored) m_frame.gasUnobserved = i == 0;
		auto start = m_frame.pendingStatements.size();
		auto value = buildExpression(_call.arguments[i]);
		drainPendingStatements(_out, start);
		if (value && !dynamic_cast<awst::VarExpression const*>(value.get())
			&& !dynamic_cast<awst::IntegerConstant const*>(value.get())
			&& !SolcFacts::yulExpressionIsMovable(_call.arguments[i], dialect))
		{
			auto target = awst::Local::fresh("__yularg_", "AssemblyBuilder.arg", value->wtype).at(loc);
			_out.push_back(awst::makeAssignmentStatement(target, std::move(value), loc));
			value = std::move(target);
		}
		args[i] = std::move(value);
	}
	m_frame.gasUnobserved = outerGasUnobserved;
	return args;
}

// ─── Builtin table ──────────────────────────────────────────────────────────
// One row per builtin that is lowered, or refused for a reason of its own. A user function is not a builtin.
AssemblyBuilder::Builtin const* AssemblyBuilder::builtin(std::string_view _name)
{
	using B = AssemblyBuilder;
	using A = std::vector<std::shared_ptr<awst::Expression>> const&;
	using L = awst::SourceLocation const&;
	using O = std::vector<std::shared_ptr<awst::Statement>>&;
	using E = std::shared_ptr<awst::Expression>;
	using Op = Arithmetic;
	constexpr auto V = Builtin::Kind::Value, S = Builtin::Kind::Statement;
	auto value = [](E (B::*handler)(A, L)) {
		return Builtin{V, [=](B& b, A a, L l, O) { return (b.*handler)(a, l); }}; };
	auto arithmetic = [](Op op) { return Builtin{V, [=](B& b, A a, L l, O) { return b.buildArithmetic(op, a, l); }}; };
	auto emits = [](void (B::*handler)(A, L, O)) {
		return Builtin{S, [=](B& b, A a, L l, O o) -> E { (b.*handler)(a, l, o); return nullptr; }}; };
	auto logs = [](int topics) {
		return Builtin{S, [=](B& b, A a, L l, O o) -> E { b.handleLog(a, topics, l, o); return nullptr; }}; };
	auto refused = [](std::variant<std::monostate, EvmFeature, char const*> why) {
		return Builtin{Builtin::Kind::Refused, {}, why}; };
	// Inside a Yul function, return/stop end the call: hand the region to the
	// caller, whose frame knows how to finish it (entry exit, self-call, ABI).
	auto halt = [](B& b, A a, L l, O o) -> E {
		if (b.m_frame.yulSubroutine) b.emitYulSubroutineReturn(l, o, std::make_pair(a[0], a[1]));
		else b.handleReturn(a, l, o);
		return nullptr;
	};
	// An environment value as a word: an account is its 32 bytes read as a number.
	auto environment = [](EvmEnvironment value) {
		return Builtin{V, [value](B& b, A, L l, O) -> E {
			auto read = buildEnvironment(value, b.m_typeMapper, l);
			return read->wtype == awst::WType::accountType() ? E(awst::makeAsBiguint(awst::makeAsBytes(std::move(read), l), l))
				: read;
		}};
	};
	static std::unordered_map<std::string_view, Builtin> const table = {
		{"add", arithmetic(Op::Add)}, {"mul", arithmetic(Op::Mul)}, {"addmod", arithmetic(Op::AddMod)},
		{"mulmod", arithmetic(Op::MulMod)}, {"mod", arithmetic(Op::Mod)}, {"div", arithmetic(Op::Div)},
		{"eq", arithmetic(Op::Eq)}, {"lt", arithmetic(Op::Lt)}, {"gt", arithmetic(Op::Gt)},
		{"and", arithmetic(Op::And)}, {"or", arithmetic(Op::Or)}, {"xor", arithmetic(Op::Xor)},
		{"shl", arithmetic(Op::Shl)}, {"shr", arithmetic(Op::Shr)}, {"sar", arithmetic(Op::Sar)},
		{"sub", arithmetic(Op::Sub)}, {"iszero", arithmetic(Op::IsZero)}, {"not", arithmetic(Op::Not)},
		{"exp", value(&B::handleExp)}, {"mload", value(&B::handleMload)}, {"byte", value(&B::handleByte)},
		{"signextend", value(&B::handleSignextend)}, {"slt", value(&B::handleSlt)}, {"tload", value(&B::handleTload)},
		{"sload", value(&B::handleSload)}, {"calldataload", value(&B::handleCalldataload)},
		{"keccak256", value(&B::handleKeccak256)}, {"extcodesize", value(&B::handleExtcodesize)},
		{"balance", value(&B::handleBalance)}, {"clz", value(&B::handleClz)},
		{"calldatacopy", value(&B::handleCalldatacopy)},
		{"sdiv", {V, [](B& b, A a, L l, O) -> E { return b.buildSignedDivMod(a, /*_isDiv=*/true, l); }}},
		{"smod", {V, [](B& b, A a, L l, O) -> E { return b.buildSignedDivMod(a, /*_isDiv=*/false, l); }}},
		{"sgt", {V, [](B& b, A a, L l, O) -> E { return b.handleSlt({a[1], a[0]}, l); }}},
		{"msize", {V, [](B& b, A, L l, O) -> E {
			b.m_typeMapper.artifacts().noteScratchUse(ScratchLayout::memorySizeSlot);
			return awst::makeIntrinsicCall("load", awst::WType::uint64Type(), l, {ScratchLayout::memorySizeSlot}); }}},
		// Nullary builtins. gas, selfbalance and the uint64 environment values return uint64; the consumer coerces
		// via ensureBiguint.
		{"gas", {V, [](B& b, A, L l, O) -> E {
			if (!b.m_frame.gasUnobserved) EvmFeaturePolicy::report(EvmFeature::GasLeft, b.m_typeMapper.profile(), l);
			return awst::makeGlobal(std::string("OpcodeBudget"), awst::WType::uint64Type(), l); }}},
		// Prefix-stripped length.
		{"returndatasize", {V, [](B& b, A, L l, O) -> E {
			return awst::makeLen(ApplicationCall::returnData(b.m_typeMapper, l), l); }}},
		// address(this) (bzero24 ++ app id); the EVM profile's 160-bit namespace
		// applies to the contract's own identity too (as address(this), caller()).
		{"address", {V, [](B& b, A, L l, O) -> E {
			std::shared_ptr<awst::Expression> addr = ExecutionContext::thisAddress(b.m_typeMapper.program(), awst::WType::bytesType(), l);
			if (b.m_typeMapper.profile().addressWidth() == AddressWidth::Evm160)
				addr = awst::makeExtractLastN(std::move(addr), 20, l);
			return awst::makeAsBiguint(std::move(addr), l); }}},
		// What the Solidity members read too (buildEnvironment).
		{"caller", environment(EvmEnvironment::Caller)}, {"callvalue", environment(EvmEnvironment::CallValue)},
		{"chainid", environment(EvmEnvironment::ChainId)}, {"number", environment(EvmEnvironment::Number)},
		{"timestamp", environment(EvmEnvironment::Timestamp)}, {"basefee", environment(EvmEnvironment::BaseFee)},
		{"blobbasefee", environment(EvmEnvironment::BlobBaseFee)}, {"gaslimit", environment(EvmEnvironment::GasLimit)},
		{"prevrandao", environment(EvmEnvironment::Prevrandao)}, {"difficulty", environment(EvmEnvironment::Difficulty)},
		{"coinbase", environment(EvmEnvironment::Coinbase)}, {"gasprice", environment(EvmEnvironment::GasPrice)},
		{"origin", environment(EvmEnvironment::Origin)}, {"slotnum", environment(EvmEnvironment::SlotNum)},
		// balance(global CurrentApplicationAddress): microAlgos always fit uint64.
		{"selfbalance", {V, [](B& b, A, L l, O) -> E {
			EvmFeaturePolicy::report(EvmFeature::AddressBalance, b.m_typeMapper.profile(), l);
			return ExecutionContext::selfBalance(b.m_typeMapper, l); }}},
		// A calldata-reading block runs in a calldata frame: the synthetic view's length.
		{"calldatasize", {V, [](B& b, A, L l, O) -> E {
			solAssert(b.m_frame.useSyntheticCalldata, "calldatasize outside a calldata frame");
			return awst::makeLen(CalldataLocals::blob(l), l); }}},
		// No value: emitted where they stand.
		{"mstore", emits(&B::handleMstore)}, {"mstore8", emits(&B::handleMstore8)}, {"revert", emits(&B::handleRevert)},
		{"tstore", emits(&B::handleTstore)}, {"sstore", emits(&B::handleSstore)},
		{"returndatacopy", emits(&B::emitReturndatacopy)},
		{"log0", logs(0)}, {"log1", logs(1)}, {"log2", logs(2)}, {"log3", logs(3)}, {"log4", logs(4)},
		{"return", {S, halt}},
		{"stop", {S, [=](B& b, A, L l, O o) -> E { return halt(b, {awst::makeZero(l), awst::makeZero(l)}, l, o); }}},
		{"invalid", {S, [](B& b, A, L l, O o) -> E {
			o.push_back(awst::makeAssertStatement(awst::makeFalse(l), l, "invalid"));
			b.m_frame.haltEmitted = true;
			return nullptr; }}},
		// Its operand ran; the value is dropped.
		{"pop", {S, [](B&, A, L, O) -> E { return nullptr; }}},
		{"mcopy", {S, [](B& b, A a, L l, O o) -> E {
			auto length = awst::makeEvalOnce(b.offsetToUint64(a[2], l), l);
			EvmMemoryAccess::copyMemRangeDirect(b.m_typeMapper, b.rangeOffset(length, a[0], l), b.rangeOffset(length, a[1], l), length, l, o);
			return nullptr; }}},
			// A low-level call is an expression in Yul, so it can occur at any depth: `x := call(...)`,
		// `pop(call(...))`, `mload(staticcall(...))`, `and(ok, call(...))`, an argument of a Yul function.
		// `delegatecall` lowers like `staticcall` under --delegate-calls (DelegateCall.h). The other call-family
		// builtins ignore their gas operand as `call` does, also when they are refused.
		{"call", {Builtin::Kind::Call}}, {"staticcall", {Builtin::Kind::Call}},
		{"delegatecall", {Builtin::Kind::Call, {}, EvmFeature::DelegateCall, true, true}},
		{"callcode", {Builtin::Kind::Refused, {}, {}, true}},
		// No AVM lowering: a compile error through the EVM feature policy, or with the given reason.
		{"blockhash", refused(EvmFeature::BlockHash)}, {"blobhash", refused(EvmFeature::BlobHash)},
		{"codesize", refused("no opcode gives the program's byte length (a program can read its own bytes only up "
			"to 4,096 bytes)")},
		{"extcodehash", refused("an address cannot be dereferenced to its code; use `address(this).codehash` "
			"for this application")},
		{"create2", refused("application IDs are assigned by the chain, so no address follows from a salt; "
			"`new C(...)` creates an application without address prediction")},
	};
	auto const row = table.find(_name);
	return row == table.end() ? nullptr : &row->second;
}

std::shared_ptr<awst::Expression> AssemblyBuilder::buildFunctionCall(
	solidity::yul::FunctionCall const& _call
)
{
	auto loc = makeLoc(_call.debugData);
	std::string funcName = getFunctionName(_call.functionName);
	if (auto constant = resolveConstantYulWord(_call))
		return awst::makeBiguintConstant(*constant, loc);

	// A low-level call lowers its side effects into the pending-statement stream and exposes the success word
	// through a fresh local for the enclosing expression. This precedes the generic argument walk:
	// handlePrecompileCall owns those raw arguments, and translating them here as well would evaluate nested side
	// effects twice.
	auto const* row = builtin(funcName);
	if (row && row->kind == Builtin::Kind::Call && (!row->needsDelegateCalls || m_typeMapper.program().delegateCalls))
	{
		std::string resultName = awst::NameGen::local("__lowlevel_call_result_", "AssemblyBuilder.lowLevelCallResult");
		handlePrecompileCall(
			_call, resultName, loc, m_frame.pendingStatements, /*_isCall=*/funcName == "call");
		return awst::makeVarExpression(resultName, awst::WType::biguintType(), loc);
	}

	// A user-defined assembly function (solc forbids builtin names).
	if (m_context->assembly->facts.functions.count(funcName))
	{
		auto const& funcDef = *m_context->assembly->facts.functions.at(funcName);
		auto ret = handleUserFunctionCall(_call, loc, m_frame.pendingStatements);
		// A single-return call publishes its own fresh temp, decoupled from
		// other frames' return-variable names.
		if (ret)
			return ret;
		// Only after handleUserFunctionCall reported why the call has no value.
		return funcDef.returnVariables.empty()
			? std::shared_ptr<awst::Expression>(awst::makeVoidConstant(loc))
			: awst::makeBiguintConstant("0", loc);
	}

	auto args = buildCallOperands(_call, m_frame.pendingStatements, row && row->gasOperandIgnored);
	if (builtinClobbersMemory(_call.functionName))
		m_frame.memWords.clear();
	if (row && row->kind == Builtin::Kind::Value)
		return row->lower(*this, args, loc, m_frame.pendingStatements);

	if (auto const* feature = row ? std::get_if<EvmFeature>(&row->refusal) : nullptr)
	{
		EvmFeaturePolicy::report(*feature, m_typeMapper.profile(), loc);
		// allowed (--allow-divergence delegatecall): fails when reached, as Solidity's does
		if (*feature == EvmFeature::DelegateCall)
		{
			auto neverTrue = awst::makeNumericCompare(awst::makeGlobal("Round", awst::WType::uint64Type(), loc),
				awst::NumericComparison::Eq, awst::makeIntegerConstant(uint64_t{0}, loc), loc);
			m_frame.pendingStatements.push_back(awst::makeExpressionStatement(
				awst::makeAssert(std::move(neverTrue), loc, "delegatecall is not supported on AVM"), loc));
		}
	}
	else if (auto const* reason = row ? std::get_if<char const*>(&row->refusal) : nullptr)
		Logger::instance().error("`" + funcName + "` is not supported on AVM: " + *reason + ".", loc);
	else
		// An opcode with no translation fails the compile, so that every gap surfaces at compile time.
		Logger::instance().error(
			"unsupported Yul builtin function `" + funcName + "`: puya-sol has no AVM translation for it.", loc);
	// Placeholder; the error stops compilation.
	return awst::makeZero(loc, awst::WType::biguintType());
}

// ─── Special-builtin handlers (buildFunctionCall table rows) ────────────────

std::shared_ptr<awst::Expression> AssemblyBuilder::handleExtcodesize(
	std::vector<std::shared_ptr<awst::Expression>> const& _args,
	awst::SourceLocation const& _loc)
{
	// Resolve the compiler's contract-value address to an application and
	// query only small metadata. Fetching AppApprovalProgram before taking
	// `len` fails for programs larger than AVM's stack byte-value limit.
	// High-level `address.code.length` calls this same shared lowering.
	auto addrBytes = awst::makeAsBytes(ensureBiguint(_args[0], _loc), _loc);
	auto appId = ApplicationTarget::resolve(m_typeMapper, std::move(addrBytes), _loc);
	if (m_typeMapper.artifacts().warnedOnce.insert("extcodesize").second)
	Logger::instance().warning(
		"`extcodesize(addr)` resolves self and zero-padded application-id "
		"addresses (this compiler's contract-value convention). It returns zero "
		"for a missing application and the allocated AVM program capacity "
		"for an existing one; AVM cannot observe an oversized program's exact "
		"byte length without materialising it.", _loc);

	return lowerAppCodeSize(
		m_typeMapper, std::move(appId), _loc, m_frame.pendingStatements, m_context->inConstructor);
}

std::shared_ptr<awst::Expression> AssemblyBuilder::handleBalance(
	std::vector<std::shared_ptr<awst::Expression>> const& _args,
	awst::SourceLocation const& _loc)
{
	// balance(addr) → AVM `balance` opcode on the 32-byte account derived
	// from addr (left-zero-padded to 32 bytes). uint64 result, same as
	// selfbalance (microAlgo balances fit uint64); the consumer coerces via
	// ensureBiguint only when it needs a biguint. NOTE: this is the AVM
	// account balance in microAlgos (NOT EVM wei), and the account must be
	// available to the txn — an arbitrary EVM address (e.g. balance(0))
	// maps to an unfunded/unavailable AVM account, so only addresses the
	// txn references (incl. address()/self) read meaningfully. The account is
	// the one a payment to addr reaches (ApplicationTarget::account): an
	// application's address (bzero24 ++ id) reads its escrow, an xchain
	// identity its A(E).
	// Same fail-closed adaptation as Solidity's `address.balance`.
	EvmFeaturePolicy::report(
		EvmFeature::AddressBalance, m_typeMapper.profile(), _loc);
	auto acct = ApplicationTarget::account(m_typeMapper, padTo32Bytes(ensureBiguint(_args[0], _loc), _loc),
		"balance target application does not exist", _loc);
	return ExecutionContext::balanceOf(m_typeMapper, std::move(acct), _loc);
}

std::shared_ptr<awst::Expression> AssemblyBuilder::handleClz(
	std::vector<std::shared_ptr<awst::Expression>> const& _args,
	awst::SourceLocation const& _loc)
{
	// clz(x) = count leading zeros (256-bit): 256 - bitlen(x). EIP-7939.
	// AVM's `bitlen` reads its arg (uint64 / biguint / bytes) as a
	// big-endian integer and returns the significant-bit count (0 for 0),
	// so no width conversion of the operand is needed. The result is in
	// [0,256] (256 only when x==0); it fits uint64 but NOT uint8, and all
	// assembly operands are 256-bit so 256-bitlen never underflows.
	// Returning uint64 (the natural type for a small result, like the
	// comparison ops return bool) is the same single stack word and lets
	// consumers coerce via ensureBiguint only when they need a biguint.
	auto x = _args[0];
	auto bitlen = awst::makeIntrinsicCall("bitlen", awst::WType::uint64Type(), _loc, {std::move(x)});
	auto c256 = awst::makeIntegerConstant(static_cast<uint64_t>(256), _loc);
	return awst::makeUInt64BinOp(std::move(c256), awst::UInt64BinaryOperator::Sub, std::move(bitlen), _loc);
}

std::shared_ptr<awst::Expression> AssemblyBuilder::handleCalldatacopy(
	std::vector<std::shared_ptr<awst::Expression>> const& _args,
	awst::SourceLocation const& _loc)
{
	solAssert(m_frame.useSyntheticCalldata, "calldatacopy outside a calldata frame");
	auto value = builder::readPaddedBytes(m_typeMapper, CalldataLocals::blob(_loc),
		ensureBiguint(_args[1], _loc), offsetToUint64(_args[2], _loc), _loc);
	writeMemRangeDyn(_args[0], std::move(value), _loc, m_frame.pendingStatements);
	return awst::makeVoidConstant(_loc);
}

} // namespace puyasol::builder
