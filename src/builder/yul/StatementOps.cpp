/// @file StatementOps.cpp
/// Yul statement translation: variable declarations, assignments, expression statements, function definitions.

#include "builder/solc/SourceAnalysis.h"
#include "builder/solc/PreparedAssembly.h"
#include "builder/types/ApplicationTarget.h"
#include "builder/types/CalldataLocals.h"
#include "builder/storage/slot/SlotHandleAccess.h"
#include "builder/yul/AssemblyBuilder.h"
#include "builder/types/FunctionPointerKind.h"
#include "builder/solc/SolcTypes.h"
#include "awst/NameGen.h"
#include "Logger.h"

#include <libsolutil/Numeric.h>

#include <string_view>
#include <unordered_map>
// yul nodes BY VALUE (the AST aliases are std::variant, which needs
// complete types). Kept out of AssemblyBuilder.h so only the TUs that
// actually instantiate them pay the ~223k lines.
#include <libyul/AST.h>
#include <libyul/Dialect.h>

namespace puyasol::builder
{

void AssemblyBuilder::buildStatement(
	solidity::yul::Statement const& _stmt,
	std::vector<std::shared_ptr<awst::Statement>>& _out
)
{
	if (m_frame.yulSubroutine && m_frame.haltEmitted)
		return;
	std::visit(
		[this, &_out](auto const& _node) {
			using T = std::decay_t<decltype(_node)>;
			if constexpr (std::is_same_v<T, solidity::yul::VariableDeclaration>)
				buildVariableDeclaration(_node, _out);
			else if constexpr (std::is_same_v<T, solidity::yul::Assignment>)
				buildAssignment(_node, _out);
			else if constexpr (std::is_same_v<T, solidity::yul::ExpressionStatement>)
				buildExpressionStatement(_node, _out);
			else if constexpr (std::is_same_v<T, solidity::yul::FunctionDefinition>)
				{} // collected before the statements are lowered
			else if constexpr (std::is_same_v<T, solidity::yul::Block>)
			{
				for (auto const& innerStmt: _node.statements)
					buildStatement(innerStmt, _out);
			}
			else if constexpr (std::is_same_v<T, solidity::yul::If>)
				buildIfStatement(_node, _out);
			else if constexpr (std::is_same_v<T, solidity::yul::ForLoop>)
				buildForLoop(_node, _out);
			else if constexpr (std::is_same_v<T, solidity::yul::Break>)
				buildBreakStatement(_node, _out);
			else if constexpr (std::is_same_v<T, solidity::yul::Continue>)
				buildContinueStatement(_node, _out);
			else if constexpr (std::is_same_v<T, solidity::yul::Leave>)
				buildLeaveStatement(_node, _out);
			else if constexpr (std::is_same_v<T, solidity::yul::Switch>)
				buildSwitchStatement(_node, _out);
			else
				static_assert(!sizeof(T), "unhandled Yul statement kind");
		},
		_stmt
	);
}

bool AssemblyBuilder::emitUserFunctionAssignment(solidity::yul::FunctionCall const& _call,
	std::vector<std::string> const& _targets, awst::SourceLocation const& _loc,
	std::vector<std::shared_ptr<awst::Statement>>& _out)
{
	if (!m_context->assembly->facts.functions.count(getFunctionName(_call.functionName))) return false;
	handleUserFunctionCall(_call, _loc, _out);
	for (size_t i = 0; i < std::min(_targets.size(), m_frame.yulSubReturnTemps.size()); ++i)
	{
		auto const& name = _targets[i];
		emitPlainYulAssignment(name, awst::makeVarExpression(m_frame.yulSubReturnTemps.at(i),
			awst::WType::biguintType(), _loc), _loc, _out);
	}
	return true;
}

void AssemblyBuilder::buildVariableDeclaration(
	solidity::yul::VariableDeclaration const& _decl,
	std::vector<std::shared_ptr<awst::Statement>>& _out
)
{
	auto loc = makeLoc(_decl.debugData);

	if (_decl.value)
		if (auto const* call = std::get_if<solidity::yul::FunctionCall>(_decl.value.get());
			call && m_context->assembly->facts.functions.count(getFunctionName(call->functionName)))
		{
			std::vector<std::string> targets;
			for (auto const& var: _decl.variables) targets.push_back(var.name.str());
			emitUserFunctionAssignment(*call, targets, loc, _out);
			return;
		}

	for (auto const& var: _decl.variables)
	{
		std::string name = var.name.str();

		// Record the initializer constant only for SINGLE-ASSIGNMENT locals —
		// the fold is flow-insensitive, so a later `name := …` (loop counter,
		// pointer bump) would leave this entry stale. A name is declared once (the block is disambiguated), and a
		// declaration lowered again (a `for` loop's post block, at each `continue`) resolves to the same word.
		// The complete solc-folded word is kept, not only literal SSA facts or the subset that fits a target offset.
		// safeDivMod needs it for a `let` modulus: read as a variable, every step of a field chain gets a branch.
		if (!m_context->assembly->facts.assignedVariables.count(name))
		{
			if (!_decl.value) m_frame.localConstants[name] = "0";
			else if (auto word = resolveConstantYulWord(*_decl.value)) m_frame.localConstants[name] = *word;
		}

		auto target = awst::makeVarExpression(name, awst::WType::biguintType(), makeLoc(var.debugData));

		std::shared_ptr<awst::Expression> value;
		if (_decl.value)
		{
			value = buildExpression(*_decl.value);
			drainPendingStatements(_out);
		}
		if (!value)
			value = awst::makeZero(loc, awst::WType::biguintType());

		// Yul values are always 256-bit.
		_out.push_back(awst::makeAssignmentStatement(std::move(target), ensureBiguint(std::move(value), loc), loc));
	}
}

void AssemblyBuilder::buildAssignment(
	solidity::yul::Assignment const& _assign,
	std::vector<std::shared_ptr<awst::Statement>>& _out
)
{
	auto loc = makeLoc(_assign.debugData);

	if (_assign.variableNames.size() > 1) // multi-var: a, b, c := f(...)
	{
		if (_assign.value)
			if (auto const* call = std::get_if<solidity::yul::FunctionCall>(_assign.value.get()))
			{
				std::vector<std::string> targets;
				for (auto const& variable: _assign.variableNames)
					targets.push_back(resolveVarRef(variable));
				if (emitUserFunctionAssignment(*call, targets, loc, _out)) return;
			}
		solAssert(false, "a Yul assignment to several variables from something else than a function of the block");
	}

	std::string name = resolveVarRef(_assign.variableNames[0]);

	// fn-ptr writes: fp.selector := expr / fp.address := expr
	// → replace3 the public selector/address slice of the profile-selected layout.
	{
		auto dotIdx = name.rfind('.');
		if (dotIdx != std::string::npos && _assign.value)
		{
			std::string suffix = name.substr(dotIdx + 1);
			std::string baseName = name.substr(0, dotIdx);
			if (auto const* pointerType = functionPointerLocal(name); pointerType && (suffix == "selector" || suffix == "address"))
			{
				auto rhs = buildExpression(*_assign.value);
				drainPendingStatements(_out);
				if (!rhs)
					return;

				int sliceWidth = (suffix == "selector") ? 4 : 8;
				int sliceOffset = (suffix == "selector") ? 8 : 0;
				if (suffix == "selector"
					&& m_typeMapper.profile().evmSelectors)
					Logger::instance().warning(
						"inline assembly assignment to an external function "
						"pointer selector updates its Solidity selector but "
						"retains the original ARC-4 routing selector; an "
						"arbitrary selector cannot be mapped without the "
						"callee ABI", loc);

				// A selector is the word's low 4 bytes. The address slot holds an application id: the
				// address (the whole word in the ARC4 profile, its low 160 bits in the EVM profile) must
				// name an application (or be zero), checked as an ABI-decoded pointer is, never cut to
				// its low 8 bytes.
				auto word = awst::makeAsBytes(ensureBiguint(std::move(rhs), loc), loc);
				auto slice = suffix == "selector"
					? awst::makeLeftPadToN(std::move(word), sliceWidth, loc)
					: awst::makeItob(ApplicationTarget::pointerId(m_typeMapper.profile(), std::move(word), loc), loc);
				auto castBack = awst::makeReinterpretCast(awst::makeReplace3(
					awst::makeAsBytes(awst::makeVarExpression(baseName, pointerType, loc), loc),
					awst::makeIntegerConstant(sliceOffset, loc), std::move(slice), loc),
					pointerType, loc);

				auto target = awst::makeVarExpression(baseName, pointerType, loc);
				_out.push_back(awst::makeAssignmentStatement(
					std::move(target), std::move(castBack), loc));
				return;
			}
		}
	}

	auto value = buildExpression(*_assign.value);
	drainPendingStatements(_out);
	emitPlainYulAssignment(std::move(name), std::move(value), loc, _out);
}

/// One plain-name Yul write (`x := V`), applying every representation
/// redirect a Solidity-backed name may carry — arena-backed pointer, static
/// calldata pointer, storage slot — plus target-typed coercion. Shared by
/// the single-var fallback and the multi-var return loop so the redirects
/// cannot diverge between them.
void AssemblyBuilder::emitPlainYulAssignment(
	std::string name,
	std::shared_ptr<awst::Expression> value,
	awst::SourceLocation const& loc,
	std::vector<std::shared_ptr<awst::Statement>>& _out
)
{
	// `.slot` writes and reads must use the same declaration binding, including
	// shadowed locals and multi-return Yul assignments.
	if (name.ends_with(".slot"))
	{
		if (!value) return;
		auto binding = m_context->bindings.structRefSlotLocals.find(name);
		name = binding != m_context->bindings.structRefSlotLocals.end()
			? binding->second : name.substr(0, name.size() - 5);
		// `q.slot := p.slot` aliases p's handle.
		if (auto handle = handleForSlot(value.get()))
		{
			auto const* carrier = handle->wtype;
			_out.push_back(awst::makeAssignmentStatement(
				awst::makeVarExpression(name, carrier, loc), std::move(handle), loc));
			return;
		}
		// Default-layout identity aliases may carry a native storage sentinel
		// (e.g. string storage), not an arithmetic operand for ensureBiguint.
		if (value->wtype == awst::WType::uint64Type())
			value = awst::makeItob(std::move(value), loc);
		if (value->wtype != awst::WType::biguintType())
			value = awst::makeAsBiguint(std::move(value), loc);
		_out.push_back(awst::makeAssignmentStatement(awst::makeVarExpression(name, awst::WType::biguintType(), loc), std::move(value), loc));
		return;
	}

	// `p.offset := ...` / `p.length := ...` of a calldata pointer: repoint through its mutable coordinate locals.
	if (auto dot = name.rfind('.'); dot != std::string::npos && m_frame.useSyntheticCalldata)
	{
		auto base = name.substr(0, dot), suffix = name.substr(dot + 1);
		if (m_frame.calldataPointerNames.contains(base) && (suffix == "offset" || suffix == "length"))
		{
			_out.push_back(awst::makeAssignmentStatement(suffix == "offset"
				? CalldataLocals::offset(base, loc, false) : CalldataLocals::length(base, loc, false),
				ensureBiguint(std::move(value), loc), loc));
			if (suffix == "offset")
				_out.push_back(awst::makeAssignmentStatement(CalldataLocals::data(base, loc),
					CalldataLocals::blob(loc), loc));
			return;
		}
	}
	if (m_frame.useSyntheticCalldata && m_frame.calldataStaticPtrNames.count(name))
	{
		if (!value)
			return;
		_out.push_back(awst::makeAssignmentStatement(
			CalldataLocals::offset(name, loc, false),
			ensureBiguint(std::move(value), loc), loc));
		_out.push_back(awst::makeAssignmentStatement(CalldataLocals::data(name, loc),
			CalldataLocals::blob(loc), loc));
		return;
	}

	// Declaration-lifetime words are cleaned only at a Solidity read/write.
	if (auto shadowed = m_frame.wordShadow.find(name); shadowed != m_frame.wordShadow.end())
		name = shadowed->second;

	// Arena-backed memory aggregate: `ret := ptr` REPOINTS the aggregate. READS
	// of the bare name already resolve to its offset var (CoreTranslation), so
	// the WRITE must land there too — otherwise the repoint is invisible and
	// value-use/return materialization reads the stale original allocation
	// (TypedMemView.clone returned its pre-copy 0-length bytes this way).
	if (auto boIt = m_frame.arenaOffsetVars.find(name); boIt != m_frame.arenaOffsetVars.end())
	{
		if (!value)
			value = awst::makeZero(loc, awst::WType::uint64Type());
		_out.push_back(awst::makeAssignmentStatement(
			awst::makeVarExpression(boIt->second, awst::WType::uint64Type(), loc),
			offsetToUint64(std::move(value), loc), loc));
		return;
	}

	auto it = m_frame.locals.find(name);
	auto const* wtype = (it != m_frame.locals.end()) ? it->second : awst::WType::biguintType();
	auto target = awst::makeVarExpression(name, wtype, loc);

	if (!value)
		value = awst::makeZero(loc, target->wtype);

	if (target->wtype != value->wtype)
	{
		if (target->wtype == awst::WType::biguintType())
			value = ensureBiguint(std::move(value), loc);
		else if (auto const* bytesType = wtypeAs<awst::BytesWType>(target->wtype);
			bytesType && bytesType->length() && *bytesType->length() > 0)
		{
			// A `bytes32` local keeps its bytes (narrower bytesN are shadowed
			// as raw words at the boundary): the word, left-aligned.
			int n = *bytesType->length();
			auto padded = padTo32Bytes(ensureBiguint(std::move(value), loc), loc);
			value = awst::makeReinterpretCast(awst::makeExtract3(std::move(padded), awst::makeZero(loc),
				awst::makeIntegerConstant(n, loc), loc), target->wtype, loc);
		}
		else if (target->wtype == awst::WType::accountType())
			value = awst::makeAsAccount(padTo32Bytes(ensureBiguint(std::move(value), loc), loc), loc);
		else if (auto const scalar = [](awst::WType const* _t) {
				return _t == awst::WType::uint64Type() || _t == awst::WType::boolType(); };
			scalar(target->wtype) || scalar(value->wtype))
			// A narrow Solidity local (an internal function pointer too) is shadowed by its word at the boundary
			// (ProgramPlan::assemblyWords): a scalar carrier has no word conversion here.
			Logger::instance().error("assembly assignment to a variable of type " + target->wtype->name()
				+ " is not supported", loc);
		else
		{
			Logger::instance().debug(
				"assembly type coercion: " + value->wtype->name() + " → " + target->wtype->name()
			);
			// Never retype the built node in place: it may be shared.
			value = awst::makeReinterpretCast(std::move(value), target->wtype, loc);
		}
	}

	_out.push_back(awst::makeAssignmentStatement(std::move(target), std::move(value), loc));
}

void AssemblyBuilder::buildExpressionStatement(
	solidity::yul::ExpressionStatement const& _stmt,
	std::vector<std::shared_ptr<awst::Statement>>& _out
)
{
	auto loc = makeLoc(_stmt.debugData);

	// Yul's grammar admits only function calls as expression statements.
	auto const* call = std::get_if<solidity::yul::FunctionCall>(&_stmt.expression);
	solAssert(call, "Yul expression statement is not a function call");
	std::string funcName = getFunctionName(call->functionName);
	if (m_context->assembly->facts.functions.count(funcName))
	{
		handleUserFunctionCall(*call, loc, _out);
		return;
	}

	// Statement-position memory writers must drop the known memory words
	// exactly like the expression path does (buildFunctionCall): otherwise
	// a builtin dispatched below (mstore8, mcopy, calldatacopy,
	// returndatacopy, codecopy, call/staticcall output copies) leaves a
	// STALE word for a later keccak256/mload to fold over —
	// `mstore(0,1) mstore8(0,0xff) sstore(keccak256(0,0x20), v)` would hash
	// the pre-mstore8 word and write the wrong storage slot. The call of `pop(call(...))` is an expression: that
	// path drops the words for it. mstore is excluded (it tracks
	// per-offset itself); over-invalidating only costs folding, never
	// correctness.
	if (builtinClobbersMemory(call->functionName))
		m_frame.memWords.clear();

	auto const* row = builtin(funcName);
	if (!row || row->kind != Builtin::Kind::Statement)
	{
		auto expr = buildExpression(_stmt.expression);
		drainPendingStatements(_out);
		if (expr) _out.push_back(awst::makeExpressionStatement(std::move(expr), loc));
		return;
	}
	auto args = buildCallOperands(*call, _out);
	drainPendingStatements(_out);
	row->lower(*this, args, loc, _out);
}


} // namespace puyasol::builder
