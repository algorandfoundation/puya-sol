#pragma once

#include <optional>

#include "awst/Node.h"
#include "builder/types/ReturnWirePlan.h"
#include "builder/memory/EvmMemoryAccess.h"
#include "builder/types/ScratchLayout.h"
#include "builder/abi/SelectorSemantics.h"
#include "builder/avm/EvmFeaturePolicy.h"
#include "builder/types/TypeMapper.h"

// ASTForward.h declares every yul node this header names (all by pointer or
// reference), so libyul/AST.h would add ~223k preprocessed lines for nothing.
// DebugData is the one thing AST.h was also supplying: makeLoc takes a
// DebugData::ConstPtr, and a NESTED typedef needs the definition. Its own
// header is 61k lines against AST.h + Dialect.h at 354k, so the swap is a net
// ~293k-line saving for each of the 18 TUs that include this file.
#include <liblangutil/DebugData.h>
#include <libyul/ASTForward.h>
// ASTAnnotations.h has to stay: InlineAssemblyAnnotation::ExternalIdentifierInfo
// is a NESTED type named by externalRefAwstName, and nested types cannot be
// forward-declared.
#include <libsolidity/ast/ASTAnnotations.h>

#include <functional>

#include <map>
#include <memory>
#include <set>
#include <string>
#include <variant>
#include <vector>

namespace puyasol::builder
{

struct PreparedAssembly;
struct FunctionContext;

/// Builds AWST nodes from Yul inline assembly blocks.
///
/// Translates EVM Yul opcodes to equivalent AVM operations using biguint arithmetic
/// (EVM uint256 ↔ AVM biguint), a scratch-slot-backed memory arena, and calldata mapping.
///
/// Memory model: EVM linear memory is simulated using AVM scratch slots.
/// mload/mstore translate to extract3/replace3 on the holding slot, supporting
/// dynamic offsets. Every slot is read/written directly in scratch via
/// loads/stores.
///
/// Implementation is split across multiple files by operation category:
///   - AssemblyBuilder.cpp      — Core: constructor, blocks, Yul subroutines, type coercion
///   - CoreTranslation.cpp      — Expression dispatch, literals, identifiers, function calls, environment opcodes
///   - ArithmeticOps.cpp        — add, sub, mul, div, mod, exp, shifts, sar, comparisons, bitwise
///   - BitwiseShiftOps.cpp      — byte, signextend
///   - SignedOps.cpp            — sdiv, smod, slt, sgt
///   - StorageOps.cpp           — sload, sstore, tload, tstore, `.slot` handles
///   - DataOps.cpp              — calldataload, keccak256, log, revert, returndata
///   - MemoryHelpers.cpp        — padTo32Bytes, exact byte-range memory access
///   - MemoryOps.cpp            — mload, mstore, mstore8, return, entry halts
///   - SyntheticCalldataOps.cpp — `__cd_blob` for dynamic calldata offsets, calldata head offsets
///   - PrecompileDispatch.cpp   — Routes call/staticcall to specific precompile handlers
///   - calls/Precompile.cpp     — shared Solidity/Yul precompile algorithms
///   - StatementOps.cpp         — Yul statement translation: let, :=, expression stmts
///   - ControlFlowOps.cpp       — if, for, break, continue, leave, switch
///   - UserFunctionOps.cpp      — calls to user-defined Yul functions
///   - AssemblyBoundary.cpp     — Solidity locals exposed to Yul
class AssemblyBuilder
{
public:
	AssemblyBuilder(
		TypeMapper& _typeMapper,
		std::string const& _sourceFile,
		std::string const& _contextName,
		bool _inConstructor = false
	);

	/// The Solidity-side bindings of one assembly block, classified once by
	/// SolInlineAssembly.
	struct BlockBindings
	{
		std::vector<std::pair<std::string, awst::WType const*>> params;
		/// `constants`: Solidity `constant` vars and state-variable `.slot`/`.offset`, name → decimal string.
		/// `structRefSlotLocals`: dotted Yul name (`ptr.slot`) → the biguint local holding a struct
		/// storage ref's slot handle, so `.slot` reads the handle, not the (non-scalar) struct.
		std::map<std::string, std::string> constants, arenaOffsetVars,
			structRefSlotLocals, wordBindings;
		/// Dynamic calldata pointers (base names; suffixed references register
		/// under the dotted name) and static ones (structs / fixed arrays, whose
		/// bare Yul name reads and writes __cd_off_<name>).
		std::set<std::string> calldataPointerNames, calldataStaticPtrNames;
		/// AWST name of an outer declaration (see externalRefAwstName).
		std::function<std::string(solidity::frontend::VariableDeclaration const&)> declName;
	};

	/// `_program`: EVM `return(o,s)` ends the application call, answering as the
	/// executing entry (`_entries`, else the raw region; `_bare`: an entry may
	/// run without application args). Otherwise it returns from this frame, or, with
	/// `_entries` (the frame's own route, its body under a modifier), a typed return
	/// ends the call as that route;
	/// `_libraryCall`: the frame is a public library call, and its caller goes on.
	void setHaltPlan(bool _program, std::vector<std::pair<std::shared_ptr<awst::Expression>,
		solidity::frontend::FunctionDefinition const*>> _entries, bool _bare, bool _libraryCall)
	{
		m_frame.frameIsProgram = _program;
		m_frame.haltEntries = std::move(_entries);
		m_frame.haltBare = _bare;
		m_frame.frameIsLibraryCall = _libraryCall;
	}

	/// Lower one block of `_function`, which must outlive this builder as `_assembly` does: the
	/// frame's calldata and return facts are the function's.
	std::vector<std::shared_ptr<awst::Statement>> buildBlock(
		PreparedAssembly const& _assembly, FunctionContext const& _function, BlockBindings _bindings);

	/// Extract function name from a Yul FunctionName (Identifier or BuiltinName).
	std::string getFunctionName(solidity::yul::FunctionName const& _name) const;

	/// AWST name for a Yul external ref: locals, function members and calldata
	/// coordinates use _declName; state vars/constants/storage coordinates stay bare.
	/// Shared by resolveVarRef and SolInlineAssembly augmentedParams keying.
	static std::string externalRefAwstName(
		solidity::frontend::InlineAssemblyAnnotation::ExternalIdentifierInfo const& _info,
		std::string const& _bareName,
		std::function<std::string(solidity::frontend::VariableDeclaration const&)> const& _declName);

	/// A calldata frame's entry: `__cd_blob` (the transaction input, or `selector ++ head ++ tail` encoded
	/// from the parameter locals), then each calldata parameter's mutable offset, length and data locals,
	/// so `.offset`/`.length` read them and `x.offset := V` repoints x into the blob. `_solTypes`: the
	/// declared solc types by name (without a usable one a parameter is a storage reference, one word);
	/// `_routes`: ARC-4 → Solidity selector mappings under --evm-selectors. Returns the least length of
	/// the blob (0: not known).
	static uint64_t prepareCalldata(TypeMapper& _types,
		std::vector<std::pair<std::string, awst::WType const*>> const& _params,
		std::map<std::string, solidity::frontend::Type const*> const& _solTypes,
		std::vector<SelectorRoute> const& _routes, std::vector<std::shared_ptr<awst::Statement>>& _out,
		awst::SourceLocation const& _loc, bool _transactionInput);

	/// Coerce to biguint (Yul: all values are uint256); no-op if already biguint.
	/// A non-scalar hard-errors; `_slotArg` (sload/sstore slot args) names it as
	/// an unmodeled `.slot` ref, e.g. a struct-member array alias.
	static std::shared_ptr<awst::Expression> ensureBiguint(
		std::shared_ptr<awst::Expression> _expr,
		awst::SourceLocation const& _loc,
		bool _slotArg = false
	);

private:
	// ── Expression translation ──────────────────────────────────────────

	std::shared_ptr<awst::Expression> buildExpression(
		solidity::yul::Expression const& _expr
	);
	std::shared_ptr<awst::Expression> buildFunctionCall(
		solidity::yul::FunctionCall const& _call
	);
	std::shared_ptr<awst::Expression> buildLiteral(
		solidity::yul::Literal const& _lit
	);
	std::shared_ptr<awst::Expression> buildIdentifier(
		solidity::yul::Identifier const& _id
	);
	/// `_gasOperandIgnored`: the call is a precompile's, which ignores its first operand (the gas).
	std::vector<std::shared_ptr<awst::Expression>> buildCallOperands(
		solidity::yul::FunctionCall const& _call,
		std::vector<std::shared_ptr<awst::Statement>>& _out, bool _gasOperandIgnored = false);

	/// The one way to name the outer Solidity var a Yul identifier references:
	/// mangled local name for registered externals, else the bare Yul name. Every
	/// assembly site naming an outer var must use this, not a raw name.str().
	std::string resolveVarRef(solidity::yul::Identifier const& _id) const;
	/// The external-function-pointer type of `_name` (`fp.selector`/`fp.address` locals), else null.
	awst::WType const* functionPointerLocal(std::string const& _name) const;

	// ── Statement translation ───────────────────────────────────────────

	void buildStatement(
		solidity::yul::Statement const& _stmt,
		std::vector<std::shared_ptr<awst::Statement>>& _out
	);
	void buildVariableDeclaration(
		solidity::yul::VariableDeclaration const& _decl,
		std::vector<std::shared_ptr<awst::Statement>>& _out
	);
	void buildAssignment(
		solidity::yul::Assignment const& _assign,
		std::vector<std::shared_ptr<awst::Statement>>& _out
	);
	bool emitUserFunctionAssignment(solidity::yul::FunctionCall const& _call,
		std::vector<std::string> const& _targets, awst::SourceLocation const& _loc,
		std::vector<std::shared_ptr<awst::Statement>>& _out);
	/// One plain-name Yul write with every Solidity-representation redirect
	/// (arena-backed pointer, static calldata pointer, storage slot) plus
	/// target-typed coercion. Shared by single- and multi-var assignments.
	void emitPlainYulAssignment(
		std::string name,
		std::shared_ptr<awst::Expression> value,
		awst::SourceLocation const& loc,
		std::vector<std::shared_ptr<awst::Statement>>& _out
	);
	void buildExpressionStatement(
		solidity::yul::ExpressionStatement const& _stmt,
		std::vector<std::shared_ptr<awst::Statement>>& _out
	);

	// ── Control flow ────────────────────────────────────────────────────
	// (implementations in ControlFlowOps.cpp)

	void buildIfStatement(
		solidity::yul::If const& _node,
		std::vector<std::shared_ptr<awst::Statement>>& _out
	);
	void buildForLoop(
		solidity::yul::ForLoop const& _node,
		std::vector<std::shared_ptr<awst::Statement>>& _out
	);
	void buildBreakStatement(
		solidity::yul::Break const& _node,
		std::vector<std::shared_ptr<awst::Statement>>& _out
	);
	void buildContinueStatement(
		solidity::yul::Continue const& _node,
		std::vector<std::shared_ptr<awst::Statement>>& _out
	);
	void buildLeaveStatement(
		solidity::yul::Leave const& _node,
		std::vector<std::shared_ptr<awst::Statement>>& _out
	);
	void buildSwitchStatement(
		solidity::yul::Switch const& _node,
		std::vector<std::shared_ptr<awst::Statement>>& _out
	);

	// ── Builtin handlers ────────────────────────────────────────────────

	/// What the lowering does with one builtin of the dialect. Every builtin that is lowered or refused for a
	/// reason of its own has a row (builtin()); one without a row has no translation, which is a compile error.
	struct Builtin
	{
		enum class Kind
		{
			Value, ///< `lower` returns its value (buildFunctionCall)
			Statement, ///< yields no value: `lower` emits it where it stands (buildExpressionStatement)
			Call, ///< a low-level call: handlePrecompileCall takes its operands as they are written
			Refused, ///< no AVM lowering: `refusal` is reported
		};
		Kind kind;
		std::function<std::shared_ptr<awst::Expression>(AssemblyBuilder&,
			std::vector<std::shared_ptr<awst::Expression>> const&, awst::SourceLocation const&,
			std::vector<std::shared_ptr<awst::Statement>>&)> lower = {}; ///< Value, Statement
		/// Refused, and a Call without the option it needs: the EVM feature that reports it, or the reason. Neither:
		/// the message of a builtin without a row.
		std::variant<std::monostate, EvmFeature, char const*> refusal = {};
		/// The gas operand is one no AVM call reads, also when the builtin is refused (buildCallOperands).
		bool gasOperandIgnored = false;
		/// A Call under --delegate-calls alone (DelegateCall.h); refused without it.
		bool needsDelegateCalls = false;
	};
	static Builtin const* builtin(std::string_view _name);

	/// The arithmetic, comparison and bit builtins: one lowering for each family.
	enum class Arithmetic
	{
		Add, Mul, AddMod, MulMod, Mod, Div, Eq, Lt, Gt, And, Or, Xor, Shl, Shr, Sar, Sub, IsZero, Not
	};
	std::shared_ptr<awst::Expression> buildArithmetic(
		Arithmetic _op,
		std::vector<std::shared_ptr<awst::Expression>> const& _args,
		awst::SourceLocation const& _loc);
	std::shared_ptr<awst::Expression> handleExp(
		std::vector<std::shared_ptr<awst::Expression>> const& _args,
		awst::SourceLocation const& _loc
	);
	std::shared_ptr<awst::Expression> handleMload(
		std::vector<std::shared_ptr<awst::Expression>> const& _args,
		awst::SourceLocation const& _loc
	);
	void handleMstore(
		std::vector<std::shared_ptr<awst::Expression>> const& _args,
		awst::SourceLocation const& _loc,
		std::vector<std::shared_ptr<awst::Statement>>& _out
	);
	void handleMstore8(
		std::vector<std::shared_ptr<awst::Expression>> const& _args,
		awst::SourceLocation const& _loc,
		std::vector<std::shared_ptr<awst::Statement>>& _out
	);
	/// ARC4 program halt: answer as the executing entry method, selected by
	/// ApplicationArgs[0], or with the raw region.
	void emitEntryHalts(
		std::vector<std::shared_ptr<awst::Expression>> const& _args,
		awst::SourceLocation const& _loc,
		std::vector<std::shared_ptr<awst::Statement>>& _out);

	void handleReturn(
		std::vector<std::shared_ptr<awst::Expression>> const& _args,
		awst::SourceLocation const& _loc,
		std::vector<std::shared_ptr<awst::Statement>>& _out
	);

	// ── Pending statements (ControlFlowOps) and sload (StorageOps) ──────
	// Drain pending statements [_from, end) into _out. Memory-bounds asserts and
	// inlined-fn side effects must precede the statement that consumes the expression.
	void drainPendingStatements(
		std::vector<std::shared_ptr<awst::Statement>>& _out, size_t _from = 0);

	std::shared_ptr<awst::Expression> handleSload(
		std::vector<std::shared_ptr<awst::Expression>> const& _args,
		awst::SourceLocation const& _loc
	);

	// ── Rows of the builtin table too large for an inline lambda ────────
	std::shared_ptr<awst::Expression> handleExtcodesize(
		std::vector<std::shared_ptr<awst::Expression>> const& _args,
		awst::SourceLocation const& _loc);
	std::shared_ptr<awst::Expression> handleBalance(
		std::vector<std::shared_ptr<awst::Expression>> const& _args,
		awst::SourceLocation const& _loc);
	std::shared_ptr<awst::Expression> handleClz(
		std::vector<std::shared_ptr<awst::Expression>> const& _args,
		awst::SourceLocation const& _loc);
	std::shared_ptr<awst::Expression> handleCalldatacopy(
		std::vector<std::shared_ptr<awst::Expression>> const& _args,
		awst::SourceLocation const& _loc);

	/// Yul byte(n, x): extract byte n from 32-byte big-endian value x.
	std::shared_ptr<awst::Expression> handleByte(
		std::vector<std::shared_ptr<awst::Expression>> const& _args,
		awst::SourceLocation const& _loc
	);

	/// Yul signextend(b, x): sign-extend from byte b to 256 bits.
	std::shared_ptr<awst::Expression> handleSignextend(
		std::vector<std::shared_ptr<awst::Expression>> const& _args,
		awst::SourceLocation const& _loc
	);

	/// Yul tload(slot): read a canonical transient word (TransientStorage).
	std::shared_ptr<awst::Expression> handleTload(
		std::vector<std::shared_ptr<awst::Expression>> const& _args,
		awst::SourceLocation const& _loc
	);

	/// Yul tstore(slot, value): write a transient word and invalidate its address shadow.
	void handleTstore(
		std::vector<std::shared_ptr<awst::Expression>> const& _args,
		awst::SourceLocation const& _loc,
		std::vector<std::shared_ptr<awst::Statement>>& _out
	);



	/// sdiv/smod shared lowering: |a| op |b| with the sign re-applied
	/// (div: sign(a) XOR sign(b); mod: sign(a)); x/0 = x%0 = 0.
	std::shared_ptr<awst::Expression> buildSignedDivMod(
		std::vector<std::shared_ptr<awst::Expression>> const& _args,
		bool _isDiv, awst::SourceLocation const& _loc
	);

	/// Yul slt(a, b): signed less-than (two's complement).
	std::shared_ptr<awst::Expression> handleSlt(
		std::vector<std::shared_ptr<awst::Expression>> const& _args,
		awst::SourceLocation const& _loc
	);


	/// Yul sstore(slot, value): EVM storage write via __storage_write.
	void handleSstore(
		std::vector<std::shared_ptr<awst::Expression>> const& _args,
		awst::SourceLocation const& _loc,
		std::vector<std::shared_ptr<awst::Statement>>& _out
	);

	/// Read 32 bytes from the synthetic EVM calldata blob, at any offset.
	std::shared_ptr<awst::Expression> handleCalldataload(
		std::vector<std::shared_ptr<awst::Expression>> const& _args,
		awst::SourceLocation const& _loc
	);

	/// Hash memory region via keccak256(offset, length).
	std::shared_ptr<awst::Expression> handleKeccak256(
		std::vector<std::shared_ptr<awst::Expression>> const& _args,
		awst::SourceLocation const& _loc
	);

	/// EVM returndatacopy: copy `size` result-buffer bytes from `offset` to `destOffset`.
	void emitReturndatacopy(
		std::vector<std::shared_ptr<awst::Expression>> const& _args,
		awst::SourceLocation const& _loc,
		std::vector<std::shared_ptr<awst::Statement>>& _out
	);

	/// Handle logN(offset, length, topic1..topicN): flatten topics ++ memory data
	/// into a single AVM `log`. _numTopics is 0..4.
	void handleLog(
		std::vector<std::shared_ptr<awst::Expression>> const& _args,
		int _numTopics,
		awst::SourceLocation const& _loc,
		std::vector<std::shared_ptr<awst::Statement>>& _out
	);

	/// Handle revert(offset, length): fail the transaction.
	void handleRevert(
		std::vector<std::shared_ptr<awst::Expression>> const& _args,
		awst::SourceLocation const& _loc,
		std::vector<std::shared_ptr<awst::Statement>>& _out
	);

	// ── Precompile dispatch ────────────────────────────────────────────

	/// Route call/staticcall to the matching precompile handler (_isCall: 7 args vs 6).
	void handlePrecompileCall(
		solidity::yul::FunctionCall const& _call,
		std::string const& _assignTarget,
		awst::SourceLocation const& _loc,
		std::vector<std::shared_ptr<awst::Statement>>& _out,
		bool _isCall
	);



	/// Read a 32-byte word at a DYNAMIC offset from memory page offset/SLOT_SIZE.
	/// Straddles stitch two slots. Returns bytes.
	/// Bounds checks live in the read expression, including inside loops/branches.
	std::shared_ptr<awst::Expression> readMemWordDyn(
		std::shared_ptr<awst::Expression> _offset,
		awst::SourceLocation const& _loc
	);

	/// Write a 32-byte word at a DYNAMIC offset via `stores(slot, replace3(loads(slot), sub, value))`.
	void writeMemWordDyn(
		std::shared_ptr<awst::Expression> _offset,
		std::shared_ptr<awst::Expression> _value32,
		awst::SourceLocation const& _loc,
		std::vector<std::shared_ptr<awst::Statement>>& _out
	);

	/// Gather [off, off+len) across scratch slots at RUNTIME offset+length
	/// (shared memory-buffer subroutine). Emits statements into _out; returns a
	/// bytes VarExpression holding exactly len bytes (a snapshot: later
	/// writes to the region cannot alias it).
	std::shared_ptr<awst::Expression> readMemRangeDyn(
		std::shared_ptr<awst::Expression> _offset,
		std::shared_ptr<awst::Expression> _length,
		awst::SourceLocation const& _loc,
		std::vector<std::shared_ptr<awst::Statement>>& _out
	);

	/// Scatter a bytes VALUE to [off, off+len(value)) across scratch slots at
	/// a RUNTIME offset (shared memory-buffer subroutine).
	void writeMemRangeDyn(
		std::shared_ptr<awst::Expression> _offset,
		std::shared_ptr<awst::Expression> _value,
		awst::SourceLocation const& _loc,
		std::vector<std::shared_ptr<awst::Statement>>& _out
	);

	/// Pad a biguint expression to exactly 32 zero-padded big-endian bytes.
	std::shared_ptr<awst::Expression> padTo32Bytes(
		std::shared_ptr<awst::Expression> _expr,
		awst::SourceLocation const& _loc
	);


	std::optional<std::string> resolveConstantYulWord(
		solidity::yul::Expression const& _expr);

	// ── Memory arena model ─────────────────────────────────────────────

	std::shared_ptr<awst::Expression> offsetToUint64(
		std::shared_ptr<awst::Expression> _offset,
		awst::SourceLocation const& _loc
	);
	/// offsetToUint64(_offset), or 0 when the uint64 `_length` is zero: a
	/// zero-length range may name any (even huge) offset.
	std::shared_ptr<awst::Expression> rangeOffset(
		std::shared_ptr<awst::Expression> _length,
		std::shared_ptr<awst::Expression> _offset,
		awst::SourceLocation const& _loc
	);
	/// `(p + k) mod 2^256` with a small constant k: uint64(p) + k when p fits
	/// 64 bits, else the exact checked path. nullptr for any other shape.
	std::shared_ptr<awst::Expression> pointerPlusConstantOffset(
		std::shared_ptr<awst::Expression> const& _offset,
		awst::SourceLocation const& _loc
	);
	/// A 256-bit EVM offset as uint64, aborting when it exceeds the uint64 range.
	std::shared_ptr<awst::Expression> checkedOffset(
		std::shared_ptr<awst::Expression> _offset,
		awst::SourceLocation const& _loc
	);

	// ── Variable tracking ───────────────────────────────────────────────

	/// True when this Yul builtin writes EVM memory in a way the known-word
	/// tracker (memWords) cannot model precisely (so every entry must be
	/// dropped). Shared by the expression and statement translation paths so
	/// the two can't drift. `mstore` is excluded: it tracks per-offset itself.
	bool builtinClobbersMemory(solidity::yul::FunctionName const& name) const;



	// ── Assembly function support ───────────────────────────────────────

	/// What a Yul function's subroutine returns, item by item: its return variables as words, then
	/// (halted, offset, size) when the function can halt. The definition and each call take it from here.
	std::vector<awst::WType const*> yulFunctionResults(solidity::yul::FunctionDefinition const& _function) const;
	/// Those items as a return type: void, the one item, or their tuple.
	awst::WType const* yulFunctionReturnType(std::vector<awst::WType const*> const& _items);

	/// Call a Yul subroutine; a terminating one's halt is finished in this frame.
	std::shared_ptr<awst::Expression> handleUserFunctionCall(
		solidity::yul::FunctionCall const& _call,
		awst::SourceLocation const& _loc,
		std::vector<std::shared_ptr<awst::Statement>>& _out
	);

	/// Emit a reachable Yul function with an isolated local scope, shared scratch
	/// memory, and an explicit calldata argument when solc's graph requires it.
	void buildYulSubroutine(
		solidity::yul::FunctionDefinition const& _funcDef,
		std::string const& _subroutineId,
		std::string const& _subroutineName
	);
	/// Return from the current Yul subroutine. A terminating function also
	/// returns (halted, offset, size): `_halt` is the EVM return region to finish.
	void emitYulSubroutineReturn(
		awst::SourceLocation const& _loc,
		std::vector<std::shared_ptr<awst::Statement>>& _out,
		std::optional<std::pair<std::shared_ptr<awst::Expression>, std::shared_ptr<awst::Expression>>> _halt = std::nullopt);
	bool inTerminatingSubroutine() const;

	// ── Utilities ───────────────────────────────────────────────────────

	awst::SourceLocation makeLoc(
		solidity::langutil::DebugData::ConstPtr const& _debugData
	);

	/// The storage handle behind a `p.slot`-derived slot value, or null.
	std::shared_ptr<awst::Expression> handleForSlot(awst::Expression const* _slot) const;
	/// A `sload`/`sstore` slot argument as a storage handle: a bound `.slot`
	/// handle, else the full-width EVM slot's handle.
	std::shared_ptr<awst::Expression> slotHandleArg(
		std::shared_ptr<awst::Expression> const& _slot, awst::SourceLocation const& _loc);

	/// Coerce biguint/uint64 to bool (non-zero = true).
	std::shared_ptr<awst::Expression> ensureBool(
		std::shared_ptr<awst::Expression> _expr,
		awst::SourceLocation const& _loc
	);

	std::shared_ptr<awst::Expression> makeBigUIntBinOp(
		std::shared_ptr<awst::Expression> _left,
		awst::BigUIntBinaryOperator _op,
		std::shared_ptr<awst::Expression> _right,
		awst::SourceLocation const& _loc
	);



	std::shared_ptr<awst::Expression> safeDivMod(
		std::shared_ptr<awst::Expression> _left,
		awst::BigUIntBinaryOperator _op,
		std::shared_ptr<awst::Expression> _right,
		awst::SourceLocation const& _loc
	);



	TypeMapper& m_typeMapper;

	/// Configuration and prepared solc facts are shared read-only after
	/// registration. Host routing belongs here; Yul stack locals never do.
	struct Context
	{
		/// Yul function parameters that every call passes the same constant, name → full-width
		/// decimal (SolcFacts::yulConstantArguments): they seed the function's localConstants.
		std::map<std::string, std::string> yulConstantValues;

		/// The block's bindings every frame reads (constants, structRefSlotLocals, declName);
		/// buildBlock moves the per-frame ones to the outer frame.
		BlockBindings bindings;

		/// The block being lowered with solc's facts about it (functions, assigned variables, external
		/// references, dialect); set by buildBlock.
		PreparedAssembly const* assembly = nullptr;

		/// solc-disambiguated Yul function name → AWST SubroutineID.
		std::map<std::string, std::string> yulFuncSubroutineIds;

		std::string sourceFile;

		std::string contextName;

		bool inConstructor = false;
	};

	/// Every outlined Yul function starts with a value-initialized frame.
	/// Scratch memory, return data and transient storage are not frame locals.
	struct Frame
	{
		/// True when the frame reads calldata through the synthetic __cd_blob.
		bool useSyntheticCalldata = false;
		/// The calldata blob is at least this long (prepareCalldata's result).
		uint64_t calldataMinBytes = 0;

		std::set<std::string> calldataPointerNames;

		std::set<std::string> calldataStaticPtrNames;

		/// True after an unconditional halt (return/stop/revert/invalid) in this
		/// frame: a subroutine skips its remaining statements and closing return.
		bool haltEmitted = false;
		/// Translating a precompile call's gas operand, which the call ignores.
		bool gasUnobserved = false;

		bool frameIsProgram = false;
		/// A public library function reached by DELEGATECALL: return/stop end it, and
		/// its caller decodes the region as the declared results.
		bool frameIsLibraryCall = false;

		/// ARC4 profile: routed methods (router selector, declaration) reaching this
		/// program frame. A halt answers for the executing one. In a frame that is not
		/// the program's: its own route, when a modifier's link calls the body.
		std::vector<std::pair<std::shared_ptr<awst::Expression>,
			solidity::frontend::FunctionDefinition const*>> haltEntries;
		bool haltBare = false;

		/// The enclosing ABI method's return wire plan (null when returns stay
		/// native, e.g. modifier chains): `return(ptr, len)` values pass through it
		/// so they match the method's wire return type.
		std::vector<builder::ReturnWireElem> const* returnWirePlan = nullptr;

		bool returnAsmWrap = false;

		std::map<std::string, awst::WType const*> locals;

		/// Narrow Solidity carriers retain the complete Yul word inside a block.
		/// The epilogue adapts the word back to the high-level representation.
		std::map<std::string, std::string> wordShadow;

		/// The word last stored at a constant memory offset: the constant of `mstore(c0, c1)`, or the name
		/// of the temp that holds the word of `mstore(c, x)`, which `mload(c)` reads. Cleared on any memory
		/// write it cannot track (non-constant mstore offset, mstore8, mcopy, calldatacopy, returndatacopy,
		/// precompile output) and around if/switch/for bodies.
		std::map<uint64_t, std::variant<uint64_t, std::string>> memWords;

		/// Constant locals by name, the full word in decimal: folded where an operand must be constant (a memory
		/// or calldata offset, a divisor, exp, a nested constant word). SOUNDNESS: only single-assignment locals
		/// may be recorded (solc's assignedVariables gates the `let` recording).
		std::map<std::string, std::string> localConstants;

		/// Assembly name → uint64 offset-var name for arena-backed aggregates.
		/// A reference resolves to the memory pointer (offset), not the value.
		std::map<std::string, std::string> arenaOffsetVars;

		/// Non-null only inside an outlined function; `leave` returns these values.
		solidity::yul::FunctionDefinition const* yulSubroutine = nullptr;

		/// Per-call temp names for subroutine return values (one per return value).
		/// Decoupled from the function's own return-var names so recursive calls
		/// don't clobber the current frame.
		std::vector<std::string> yulSubReturnTemps;

		awst::WType const* returnType = nullptr;

		std::vector<solidity::frontend::Type const*> returnSolTypes;

		/// Expression-level side effects waiting to be prepended; drained by statement handlers.
		std::vector<std::shared_ptr<awst::Statement>> pendingStatements;

		/// `p.slot` of a storage pointer (and `add(p.slot, k)`): the EVM slot
		/// value built for it, mapped to the pointer's handle (+ k). sload,
		/// sstore and `.slot :=` of such a value use the handle itself, which
		/// names the same word as typed code without a slot round trip. Each
		/// entry holds its slot node so the key address is never reused.
		std::map<awst::Expression const*, std::pair<std::shared_ptr<awst::Expression const>,
			std::shared_ptr<awst::Expression>>> slotHandles;

		/// For-loop post body; `continue` emits it before LoopContinue (Yul semantics).
		std::vector<solidity::yul::Statement> const* forLoopPost = nullptr;
	};

	Context& prepareContext()
	{
		if (!m_preparingContext)
		{
			m_preparingContext = std::make_shared<Context>(*m_context);
			m_context = m_preparingContext;
		}
		return *m_preparingContext;
	}
	AssemblyBuilder(TypeMapper& _types, std::shared_ptr<Context const> _context)
		: m_typeMapper(_types), m_context(std::move(_context)) {}
	AssemblyBuilder(AssemblyBuilder const&) = delete;
	AssemblyBuilder& operator=(AssemblyBuilder const&) = delete;

	std::shared_ptr<Context> m_preparingContext;
	std::shared_ptr<Context const> m_context;
	Frame m_frame;

};

} // namespace puyasol::builder
