#include "awst/NameGen.h"
#include "builder/types/CalldataLocals.h"
#include "builder/types/TypeCoercion.h"
#include "builder/avm/BigUIntMathHelpers.h"
#include "builder/solc/SourceLocConvert.h"
#include "builder/analysis/CompilationSession.h"
#include "builder/context/TranslationContext.h"
#include "builder/avm/BuildArtifacts.h"
#include "builder/solc/SolcFacts.h"
#include "builder/solc/PreparedAssembly.h"
#include "builder/yul/AssemblyBuilder.h"
#include "builder/solc/SourceAnalysis.h"
#include "builder/solc/SolcTypes.h"
#include "Logger.h"

#include <liblangutil/DebugData.h>
#include <libyul/backends/evm/EVMDialect.h>
#include <libevmasm/Instruction.h>

#include <algorithm>
#include <optional>
// yul nodes BY VALUE (the AST aliases are std::variant, which needs
// complete types). Kept out of AssemblyBuilder.h so only the TUs that
// actually instantiate them pay the ~223k lines.
#include <libyul/AST.h>
#include <libyul/Dialect.h>

namespace puyasol::builder
{

std::string AssemblyBuilder::getFunctionName(
	solidity::yul::FunctionName const& _name) const
{
	if (auto const* ident = std::get_if<solidity::yul::Identifier>(&_name))
		return ident->name.str();
	solAssert(m_context->assembly, "Yul builtin has no prepared solc dialect");
	return std::string(m_context->assembly->dialect->builtin(std::get<solidity::yul::BuiltinName>(_name).handle).name);
}

AssemblyBuilder::AssemblyBuilder(
	TypeMapper& _typeMapper,
	std::string const& _sourceFile,
	std::string const& _contextName,
	bool _inConstructor
)
	: m_typeMapper(_typeMapper), m_preparingContext(std::make_shared<Context>()),
	  m_context(m_preparingContext)
{
	m_preparingContext->sourceFile = _sourceFile;
	m_preparingContext->contextName = _contextName;
	m_preparingContext->inConstructor = _inConstructor;
}

// ─── Public entry point ─────────────────────────────────────────────────────

std::vector<std::shared_ptr<awst::Statement>> AssemblyBuilder::buildBlock(
	PreparedAssembly const& _assembly, FunctionContext const& _function, BlockBindings _bindings)
{
	auto& context = prepareContext();
	auto const& _block = _assembly.block;
	context.assembly = &_assembly;
	// The builder is fresh (one per assembly block): its frame and context start empty.
	m_frame.returnType = _function.returnType;
	m_frame.returnSolTypes = _function.returnSolTypes();
	if (_function.encodeReturnsAtBuildTime) m_frame.returnWirePlan = &_function.returnWirePlan;
	m_frame.returnAsmWrap = _function.returnAsmWrap;
	m_frame.useSyntheticCalldata = _function.hasCalldataFrame;
	m_frame.calldataMinBytes = _function.calldataMinBytes;
	auto const& yulFacts = _assembly.facts;
	m_frame.arenaOffsetVars = std::move(_bindings.arenaOffsetVars);
	m_frame.wordShadow = std::move(_bindings.wordBindings);
	m_frame.calldataPointerNames = std::move(_bindings.calldataPointerNames);
	m_frame.calldataStaticPtrNames = std::move(_bindings.calldataStaticPtrNames);
	for (auto const& [name, type]: _bindings.params)
		m_frame.locals[name] = type ? type : awst::WType::biguintType();
	context.bindings = std::move(_bindings);
	context.yulConstantValues = SolcFacts::yulConstantArguments(_assembly, context.bindings.constants);

	// solc owns Yul function discovery, reachability, and recursion semantics.
	for (auto const& name: yulFacts.reachableFunctions)
		context.yulFuncSubroutineIds[name] = m_context->contextName + "::__yul_" + name;
	m_preparingContext.reset(); // publish immutable context before outlining children
	// Register every ID before lowering any body, including mutually recursive
	// and forward calls. Definition/map order must not affect dispatch.
	for (auto const& [name, subId]: m_context->yulFuncSubroutineIds)
	{
		std::string safeCtx = m_context->contextName;
		std::replace(safeCtx.begin(), safeCtx.end(), '.', '_');
		std::string subName = "__yul_" + safeCtx + "_" + name;
		buildYulSubroutine(*yulFacts.functions.at(name), subId, subName);
	}

	// Second pass: translate statements (function definitions were collected in the first)
	std::vector<std::shared_ptr<awst::Statement>> result;
	for (auto const& stmt: _block.statements)
		buildStatement(stmt, result);

	// Drain any statements still pending after the last statement: a bare
	// expression-statement builtin whose handler queues its effect (e.g. a
	// trailing `calldatacopy(...)`) would otherwise lose its memory write.
	drainPendingStatements(result);

	return result;
}


namespace
{
/// `x` when `_expr` is a uint64 `x` lifted to biguint (`itob`), else null.
std::shared_ptr<awst::Expression> liftedUint64(std::shared_ptr<awst::Expression> const& _expr)
{
	auto const* cast = dynamic_cast<awst::ReinterpretCast const*>(_expr.get());
	auto const* itob = cast ? dynamic_cast<awst::IntrinsicCall const*>(cast->expr.get()) : nullptr;
	if (!itob || itob->opCode != "itob" || itob->stackArgs.size() != 1
		|| itob->stackArgs[0]->wtype != awst::WType::uint64Type())
		return nullptr;
	return itob->stackArgs[0];
}
} // namespace

std::shared_ptr<awst::Expression> AssemblyBuilder::offsetToUint64(
	std::shared_ptr<awst::Expression> _offset,
	awst::SourceLocation const& _loc
)
{
	if (_offset->wtype == awst::WType::uint64Type())
		return _offset;
	// A literal (a constant local reads as one). Source arithmetic is folded by solc before lowering: never
	// reinterpret arbitrary AWST biguint arithmetic as wrapping native uint64 arithmetic.
	if (auto constant = awst::uint64Literal(_offset.get()))
		return awst::makeIntegerConstant(*constant, _loc);
	if (auto fast = pointerPlusConstantOffset(_offset, _loc))
		return fast;
	return checkedOffset(std::move(_offset), _loc);
}

std::shared_ptr<awst::Expression> AssemblyBuilder::rangeOffset(
	std::shared_ptr<awst::Expression> _length,
	std::shared_ptr<awst::Expression> _offset,
	awst::SourceLocation const& _loc
)
{
	return awst::makeConditional(awst::makeNumericCompare(std::move(_length), awst::NumericComparison::Eq,
		awst::makeZero(_loc), _loc), awst::makeZero(_loc), offsetToUint64(std::move(_offset), _loc),
		awst::WType::uint64Type(), _loc);
}


std::shared_ptr<awst::Expression> AssemblyBuilder::pointerPlusConstantOffset(
	std::shared_ptr<awst::Expression> const& _offset,
	awst::SourceLocation const& _loc
)
{
	// `add(p, k)` used as a memory offset arrives as (p + k) mod 2^256. When p
	// has at most 64 significant bits (one `bitlen`), the offset is
	// uint64(p) + k: no wrap is possible, and the native add aborts exactly
	// where the EVM offset would exceed the uint64 range. Any wider p takes
	// the exact biguint path, wrap included. One shared subroutine (a call
	// site stays push p, push k, callsub): about 22 opcodes instead of the
	// `b+`, the `b%` by 2^256 and the range check (about 46) for the common
	// pointer-plus-field-offset access.
	// The wrap is absent when the sum is provably below 2^256 (wrapMod256).
	auto const* sum = dynamic_cast<awst::BigUIntBinaryOperation const*>(_offset.get());
	if (sum && sum->op == awst::BigUIntBinaryOperator::Mod && sum->left && sum->right)
	{
		auto const* modulus = dynamic_cast<awst::IntegerConstant const*>(sum->right.get());
		if (!modulus || solidity::bigint(modulus->value) != (solidity::bigint(1) << 256))
			return nullptr;
		sum = dynamic_cast<awst::BigUIntBinaryOperation const*>(sum->left.get());
	}
	if (!sum || sum->op != awst::BigUIntBinaryOperator::Add || !sum->left || !sum->right)
		return nullptr;
	for (size_t side = 0; side < 2; ++side)
	{
		auto const k = awst::uint64Literal((side == 0 ? sum->right : sum->left).get());
		if (!k || *k >= (uint64_t{1} << 32)) continue;
		uint64_t const kv = *k;
		// A uint64 pointer: the native add is the helper's narrow path.
		if (auto narrow = liftedUint64(side == 0 ? sum->left : sum->right))
			return awst::makeUInt64BinOp(std::move(narrow), awst::UInt64BinaryOperator::Add,
				awst::makeIntegerConstant(kv, _loc), _loc);
		std::string const id = "__puyasol_pointer_offset";
		auto call = awst::makeSubroutineCall(awst::SubroutineID{id}, awst::WType::uint64Type(), _loc, {
			{std::nullopt, ensureBiguint(side == 0 ? sum->left : sum->right, _loc)},
			{std::nullopt, awst::makeIntegerConstant(kv, _loc)}});
		outlinedHelper(m_typeMapper.artifacts(), id, [&] { return id; }, {{"pointer", awst::WType::biguintType(), _loc},
			{"field", awst::WType::uint64Type(), _loc}}, awst::WType::uint64Type(), /*_pure=*/false, _loc,
			[&](awst::Block& body) {
				auto pointer = awst::makeVarExpression("pointer", awst::WType::biguintType(), _loc);
				auto field = awst::makeVarExpression("field", awst::WType::uint64Type(), _loc);
				auto bitlen = awst::makeIntrinsicCall("bitlen", awst::WType::uint64Type(), _loc, {pointer});
				auto narrow = awst::makeBlock(_loc);
				narrow->body.push_back(awst::makeReturnStatement(awst::makeUInt64BinOp(
					awst::makeBiguintToUInt64(pointer, _loc), awst::UInt64BinaryOperator::Add, field, _loc), _loc));
				body.body.push_back(awst::makeIfElse(awst::makeNumericCompare(std::move(bitlen),
					awst::NumericComparison::Lte, awst::makeIntegerConstant(static_cast<uint64_t>(64), _loc), _loc),
					std::move(narrow), nullptr, _loc));
				body.body.push_back(awst::makeReturnStatement(checkedOffset(wrapMod256(makeBigUIntBinOp(
					pointer, awst::BigUIntBinaryOperator::Add, ensureBiguint(field, _loc), _loc), _loc), _loc), _loc));
			});
		return call;
	}
	return nullptr;
}


std::shared_ptr<awst::Expression> AssemblyBuilder::checkedOffset(
	std::shared_ptr<awst::Expression> _offset,
	awst::SourceLocation const& _loc
)
{
	// Keep the high bits until validation. Truncating first could turn an
	// out-of-range Yul address into an unrelated valid scratch-memory address.
	if (auto narrow = liftedUint64(_offset))
		return narrow;
	std::string const id = "__puyasol_checked_offset";
	auto call = awst::makeSubroutineCall(awst::SubroutineID{id}, awst::WType::uint64Type(), _loc, {
		{std::nullopt, ensureBiguint(std::move(_offset), _loc)}});
	outlinedHelper(m_typeMapper.artifacts(), id, [&] { return id; }, {{"word", awst::WType::biguintType(), _loc}},
		awst::WType::uint64Type(), /*_pure=*/false, _loc, [&](awst::Block& body) {
			auto word = awst::makeVarExpression("word", awst::WType::biguintType(), _loc);
			auto fits = awst::makeNumericCompare(word, awst::NumericComparison::Lte,
				awst::makeBiguintConstant("18446744073709551615", _loc), _loc);
			auto pair = awst::makeTupleExpression(awst::withFlag(awst::WType::uint64Type()), _loc);
			pair->items = {awst::makeBiguintToUInt64(word, _loc), std::move(fits)};
			body.body.push_back(awst::makeReturnStatement(awst::makeCheckedMaybe(std::move(pair), awst::WType::uint64Type(),
				"EVM offset exceeds AVM uint64 range", _loc), _loc));
		});
	return call;
}

// ─── Source location helper ─────────────────────────────────────────────────

awst::SourceLocation AssemblyBuilder::makeLoc(
	solidity::langutil::DebugData::ConstPtr const& _debugData
)
{
	if (_debugData)
		return m_typeMapper.sourceMap().toAwstLoc(
			m_context->sourceFile, _debugData->nativeLocation);
	return awst::SourceLocation(m_context->sourceFile);
}

// ─── AWST helper ────────────────────────────────────────────────────────────

std::shared_ptr<awst::Expression> AssemblyBuilder::ensureBiguint(
	std::shared_ptr<awst::Expression> _expr,
	awst::SourceLocation const& _loc,
	bool _slotArg
)
{
	if (!_expr || !_expr->wtype)
		return _expr;

	// A bool is its 0/1 stack value. arc4.uintN: exactly N/8 big-endian bytes, no length
	// prefix — raw bytes ARE the value. In-expression integers are already biguint; this
	// fires when an arc4 numeric leaks from the ABI/storage boundary.
	if (_expr->wtype == awst::WType::boolType())
		_expr = awst::makeReinterpretCast(std::move(_expr), awst::WType::uint64Type(), _loc);
	else if (_expr->wtype->kind() == awst::WTypeKind::ARC4UIntN)
		_expr = awst::makeAsBytes(std::move(_expr), _loc);
	// An account is 32 raw bytes (every assembly read of an `address` param, e.g. Solady's
	// `or(newOwner, shl(255, iszero(newOwner)))` in `_setOwner`).
	if (_expr->wtype == awst::WType::biguintType() || _expr->wtype == awst::WType::uint64Type()
		|| _expr->wtype == awst::WType::accountType() || _expr->wtype->kind() == awst::WTypeKind::Bytes)
		return promoteToBiguint(std::move(_expr), _loc);

	// Non-scalar (array/struct/tuple/reference-array) has no integer value (e.g. EVM
	// pointer arithmetic like add(array, 0x20) is meaningless on AVM's slot model).
	// Hard-error instead of coercing to 0 silently; return placeholder so the build
	// surfaces further errors in the same run. As a slot argument it is an UNMODELED
	// `.slot` reference (e.g. a local storage ref to a struct-member array:
	// `uint256[] storage x = s.x; sstore(x.slot, ...)`): the write would land on an
	// arbitrary slot.
	Logger::instance().error(_slotArg
		? "unmodeled .slot reference (type '" + _expr->wtype->name()
			+ "') used as a storage slot — sload/sstore through this alias is not"
			" supported yet (storage refs to struct-member aggregates)"
		: "cannot coerce non-scalar type '" + _expr->wtype->name()
			+ "' to biguint in assembly arithmetic — no integer value",
		_loc
	);
	return awst::makeBiguintConstant("0", _loc);
}

std::shared_ptr<awst::Expression> AssemblyBuilder::ensureBool(
	std::shared_ptr<awst::Expression> _expr,
	awst::SourceLocation const& _loc
)
{
	if (!_expr)
		return _expr;

	if (_expr->wtype == awst::WType::boolType())
		return _expr;

	// Yul: non-zero = true.
	if (auto const* wtype = _expr->wtype; wtype == awst::WType::biguintType() || wtype == awst::WType::uint64Type())
		return awst::makeNumericCompare(std::move(_expr), awst::NumericComparison::Ne, awst::makeZero(_loc, wtype), _loc);

	// Yul `if value {}` admits any uint256, including fixed-size bytes (e.g. bytes32 EIP-712
	// hashes, Solady _ERC1967_IMPLEMENTATION_SLOT). Compare to zero buffer of matching length —
	// satisfies puya's bool-only IfElse validator.
	if (_expr->wtype && _expr->wtype->kind() == awst::WTypeKind::Bytes)
	{
		auto const* bw = wtypeAs<awst::BytesWType>(_expr->wtype);
		size_t len = (bw && bw->length()) ? static_cast<size_t>(*bw->length()) : 32u;
		auto zeros = awst::makeBytesConstant(
			std::vector<uint8_t>(len, 0), _loc,
			awst::BytesEncoding::Base16, _expr->wtype);
		return awst::makeBytesComparison(std::move(_expr), awst::EqualityComparison::Ne, std::move(zeros), _loc);
	}

	// Any other scalar (address/contract accounts, arc4 numerics) is its word:
	// nonzero = true. ensureBiguint rejects aggregates loudly.
	return awst::makeNumericCompare(ensureBiguint(std::move(_expr), _loc),
		awst::NumericComparison::Ne, awst::makeBiguintConstant("0", _loc), _loc);
}

std::shared_ptr<awst::Expression> AssemblyBuilder::makeBigUIntBinOp(
	std::shared_ptr<awst::Expression> _left,
	awst::BigUIntBinaryOperator _op,
	std::shared_ptr<awst::Expression> _right,
	awst::SourceLocation const& _loc
)
{
	return awst::makeBigUIntBinOp(ensureBiguint(std::move(_left), _loc), _op, ensureBiguint(std::move(_right), _loc), _loc);
}

std::shared_ptr<awst::Expression> AssemblyBuilder::safeDivMod(
	std::shared_ptr<awst::Expression> _left,
	awst::BigUIntBinaryOperator _op,
	std::shared_ptr<awst::Expression> _right,
	awst::SourceLocation const& _loc
)
{
	// A divisor that is a compile-time non-zero constant cannot hit the AVM
	// panic, so the guard is pure overhead — and it is not cheap: its ternary
	// costs three basic blocks, and poseidon's 816 mulmods over one field prime
	// chained ~2500 of them into a single straight-line body, which puya's SSA
	// reader walks recursively until Python's stack gives out.
	// Only literal nodes qualify (a constant local reads as its literal at full
	// width), spelled in decimal digits with one non-zero: a non-decimal
	// spelling (an unconverted 0x literal) is rejected rather than guessed at.
	auto const* divisor = dynamic_cast<awst::IntegerConstant const*>(_right.get());
	if (divisor && !divisor->value.empty()
		&& divisor->value.find_first_not_of("0123456789") == std::string::npos
		&& divisor->value.find_first_not_of('0') != std::string::npos)
		return makeBigUIntBinOp(
			std::move(_left), _op, ensureBiguint(std::move(_right), _loc), _loc);

	// EVM div/mod by zero returns 0; AVM panics. Emit: right != 0 ? left op right : 0.
	// Materialize the divisor once — it appears in both the guard and the op;
	// reusing the shared pointer would evaluate it twice (makeEvalOnce =
	// OperandPlan primitive; skips SE on a constant/var divisor).
	auto right = awst::makeEvalOnce(ensureBiguint(std::move(_right), _loc), _loc);

	auto cond = awst::makeNumericCompare(
		right, awst::NumericComparison::Ne, awst::makeBiguintConstant("0", _loc), _loc);

	auto divExpr = makeBigUIntBinOp(std::move(_left), _op, right, _loc);

	return awst::makeConditional(
		std::move(cond), std::move(divExpr), awst::makeBiguintConstant("0", _loc),
		awst::WType::biguintType(), _loc);
}

void AssemblyBuilder::buildYulSubroutine(
	solidity::yul::FunctionDefinition const& _funcDef,
	std::string const& _subroutineId,
	std::string const& _subroutineName
)
{
	auto loc = makeLoc(_funcDef.debugData);

	// Keep compilation facts and host-contract routing, but isolate the local
	// scope. solc forbids capturing outer stack variables in a Yul function.
	// Scratch memory/returndata/transient state are already shared by callsub;
	// calldata is the sole synthetic buffer passed explicitly below.
	AssemblyBuilder child(m_typeMapper, m_context);
	child.m_frame.yulSubroutine = &_funcDef;
	child.m_frame.useSyntheticCalldata = m_context->assembly->facts.calldataFunctions.count(_funcDef.name.str());
	// The function is handed the calldata of the block it is defined in.
	child.m_frame.calldataMinBytes = m_frame.calldataMinBytes;

	awst::WType const* retType = yulFunctionReturnType(yulFunctionResults(_funcDef));
	child.m_frame.returnType = retType;


	std::vector<awst::SubroutineArgument> subArgs;
	for (auto const& p: _funcDef.parameters)
	{
		std::string pName = p.name.str();
		if (auto constant = m_context->yulConstantValues.find(pName); constant != m_context->yulConstantValues.end())
			child.m_frame.localConstants[pName] = constant->second;
		subArgs.emplace_back(
			pName, awst::WType::biguintType(), makeLoc(p.debugData));
	}
	if (child.m_frame.useSyntheticCalldata)
		subArgs.emplace_back(CalldataLocals::blobName(), awst::WType::bytesType(), loc);

	std::vector<std::shared_ptr<awst::Statement>> bodyStmts;
	// Init return vars to 0 (Yul default)
	for (auto const& r: _funcDef.returnVariables)
	{
		auto rLoc = makeLoc(r.debugData);
		auto target = awst::makeVarExpression(r.name.str(), awst::WType::biguintType(), rLoc);
		auto zero = awst::makeZero(rLoc, awst::WType::biguintType());
		bodyStmts.push_back(awst::makeAssignmentStatement(std::move(target), std::move(zero), rLoc));
	}

	for (auto const& stmt: _funcDef.body.statements)
		child.buildStatement(stmt, bodyStmts);
	child.drainPendingStatements(bodyStmts);
	if (!child.m_frame.haltEmitted)
		child.emitYulSubroutineReturn(loc, bodyStmts);

	auto block = awst::makeBlock(loc);
	block->body = std::move(bodyStmts);

	auto sub = awst::makeSubroutine(
		_subroutineId, _subroutineName, std::move(subArgs),
		retType, std::move(block), /*pure=*/false, loc);

	m_typeMapper.artifacts().pendingYulSubroutines.push_back(std::move(sub));
}

bool AssemblyBuilder::inTerminatingSubroutine() const
{
	return m_frame.yulSubroutine
		&& m_context->assembly->facts.terminatingFunctions.count(m_frame.yulSubroutine->name.str());
}

void AssemblyBuilder::emitYulSubroutineReturn(
	awst::SourceLocation const& _loc,
	std::vector<std::shared_ptr<awst::Statement>>& _out,
	std::optional<std::pair<std::shared_ptr<awst::Expression>, std::shared_ptr<awst::Expression>>> _halt)
{
	std::vector<std::shared_ptr<awst::Expression>> items;
	for (auto const& r: m_frame.yulSubroutine->returnVariables)
		items.push_back(awst::makeVarExpression(r.name.str(), awst::WType::biguintType(), _loc));
	if (inTerminatingSubroutine())
	{
		// The region as uint64s, narrowed once here: the offset only for a
		// nonzero size (a zero-length return may name any offset).
		std::shared_ptr<awst::Expression> offset = awst::makeZero(_loc), size = awst::makeZero(_loc);
		if (_halt && _halt->first->wtype == awst::WType::uint64Type() && _halt->second->wtype == awst::WType::uint64Type())
			std::tie(offset, size) = *_halt;
		else if (_halt)
		{
			size = awst::makeEvalOnce(offsetToUint64(_halt->second, _loc), _loc);
			offset = rangeOffset(size, _halt->first, _loc);
		}
		items.push_back(_halt ? awst::makeTrue(_loc) : awst::makeFalse(_loc));
		items.push_back(std::move(offset));
		items.push_back(std::move(size));
	}
	std::shared_ptr<awst::Expression> value;
	if (items.size() == 1)
		value = std::move(items.front());
	else if (items.size() > 1)
	{
		auto tuple = awst::makeTupleExpression(m_frame.returnType, _loc);
		tuple->items = std::move(items);
		value = std::move(tuple);
	}
	_out.push_back(awst::makeReturnStatement(std::move(value), _loc));
	m_frame.haltEmitted = true;
}

} // namespace puyasol::builder
