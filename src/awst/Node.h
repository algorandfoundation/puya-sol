#pragma once

#include "SourceLocation.h"
#include "awst/WType.h"
#include "awst/NameGen.h"
#include "Logger.h"

#include <algorithm>
#include <initializer_list>
#include <iterator>
#include <map>
#include <memory>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <variant>
#include <vector>

namespace puyasol::awst
{

// ─── Forward declarations ───────────────────────────────────────────────────

struct Expression;
struct Statement;
struct Block;

// ─── Enums ──────────────────────────────────────────────────────────────────

enum class UInt64BinaryOperator
{
	Add,
	Sub,
	Mult,
	FloorDiv,
	Mod,
	Pow,
	LShift,
	RShift,
	BitOr,
	BitXor,
	BitAnd
};

enum class BigUIntBinaryOperator
{
	Add,
	Sub,
	Mult,
	FloorDiv,
	Mod,
	BitOr,
	BitXor,
	BitAnd
};

enum class BytesBinaryOperator
{
	Add,
	BitOr,
	BitXor,
	BitAnd
};

enum class NumericComparison
{
	Eq,
	Ne,
	Lt,
	Lte,
	Gt,
	Gte
};

enum class EqualityComparison
{
	Eq,
	Ne
};

enum class BinaryBooleanOperator
{
	And,
	Or
};

enum class BytesEncoding
{
	Unknown,
	Base16,
	Base32,
	Base64,
	Utf8
};

enum class AppStorageKind
{
	AppGlobal,
	AccountLocal,
	Box
};

enum class OnCompletionAction
{
	NoOp = 0,
	OptIn = 1,
	CloseOut = 2,
	ClearState = 3,
	UpdateApplication = 4,
	DeleteApplication = 5
};

enum class ARC4CreateOption
{
	Allow = 1,
	Require = 2,
	Disallow = 3
};

// ─── Helper structs ─────────────────────────────────────────────────────────

struct MethodDocumentation
{
	std::optional<std::string> description;
	std::map<std::string, std::string> args;
	std::optional<std::string> returns;
};

struct CallArg
{
	std::optional<std::string> name;
	std::shared_ptr<Expression> value;
};

// ─── SubroutineTarget (tagged union) ────────────────────────────────────────

struct SubroutineID
{
	std::string target;
};

struct InstanceMethodTarget
{
	std::string memberName;
};

struct InstanceSuperMethodTarget
{
	std::string memberName;
};

struct ContractMethodTarget
{
	std::string cref;
	std::string memberName;
};

using SubroutineTarget = std::variant<
	SubroutineID,
	InstanceMethodTarget,
	InstanceSuperMethodTarget,
	ContractMethodTarget>;

// ─── ARC4MethodConfig (tagged union) ────────────────────────────────────────

struct ARC4BareMethodConfig
{
	SourceLocation sourceLocation;
	std::vector<int> allowedCompletionTypes;
	int create = 3; // ARC4CreateOption::Disallow
};

struct ARC4ABIMethodConfig
{
	SourceLocation sourceLocation;
	std::vector<int> allowedCompletionTypes;
	int create = 3;
	std::string name;
	bool readonly = false;
};

using ARC4MethodConfig = std::variant<ARC4BareMethodConfig, ARC4ABIMethodConfig>;

/// A NoOp-only ABI route, never at creation.
inline ARC4ABIMethodConfig makeAbiMethodConfig(std::string _name, SourceLocation _loc, bool _readonly = false)
{
	ARC4ABIMethodConfig config;
	config.sourceLocation = std::move(_loc);
	config.allowedCompletionTypes = {static_cast<int>(OnCompletionAction::NoOp)};
	config.name = std::move(_name);
	config.readonly = _readonly;
	return config;
}

// ─── Expressions ────────────────────────────────────────────────────────────

struct Expression
{
	virtual ~Expression() = default;
	virtual std::string nodeType() const = 0;
	SourceLocation sourceLocation;
	WType const* wtype = WType::voidType();
};

// Allocate a node at `loc`; the second overload also sets `wtype`. Every
// factory below starts here, so location and type are assigned first (in this
// order) before the node-specific fields.
template<typename T>
std::shared_ptr<T> makeNode(SourceLocation loc)
{
	auto node = std::make_shared<T>();
	node->sourceLocation = std::move(loc);
	return node;
}

template<typename T>
std::shared_ptr<T> makeNode(SourceLocation loc, WType const* wtype)
{
	auto node = makeNode<T>(std::move(loc));
	node->wtype = wtype;
	return node;
}

struct IntegerConstant: Expression
{
	std::string nodeType() const override { return "IntegerConstant"; }
	std::string value; // use string for biguint support
};

// wtype defaults to uint64Type(); pass biguintType() for values >2^64.
inline std::shared_ptr<IntegerConstant> makeIntegerConstant(
	std::string value,
	SourceLocation loc,
	WType const* wtype = WType::uint64Type())
{
	auto node = makeNode<IntegerConstant>(std::move(loc), wtype);
	node->value = std::move(value);
	return node;
}

// uint64_t overload — converts to string internally.
inline std::shared_ptr<IntegerConstant> makeIntegerConstant(
	uint64_t value,
	SourceLocation loc,
	WType const* wtype = WType::uint64Type())
{
	return makeIntegerConstant(std::to_string(value), std::move(loc), wtype);
}

// Shorthand for makeIntegerConstant(value, loc, biguintType()).
inline std::shared_ptr<IntegerConstant> makeBiguintConstant(
	std::string value, SourceLocation loc)
{
	return makeIntegerConstant(std::move(value), std::move(loc), WType::biguintType());
}

// Common 0/1 shorthands. Pass biguintType() for biguint zero/one.
inline std::shared_ptr<IntegerConstant> makeZero(
	SourceLocation loc, WType const* wtype = WType::uint64Type())
{
	return makeIntegerConstant("0", std::move(loc), wtype);
}
inline std::shared_ptr<IntegerConstant> makeOne(
	SourceLocation loc, WType const* wtype = WType::uint64Type())
{
	return makeIntegerConstant("1", std::move(loc), wtype);
}

// An OnCompletion value as the uint64 of the transaction field.
inline std::shared_ptr<IntegerConstant> makeOnCompletionConstant(OnCompletionAction action, SourceLocation loc)
{
	return makeIntegerConstant(static_cast<uint64_t>(action), std::move(loc));
}

struct BoolConstant: Expression
{
	std::string nodeType() const override { return "BoolConstant"; }
	bool value = false;
};

inline std::shared_ptr<BoolConstant> makeBoolConstant(bool value, SourceLocation loc)
{
	auto node = makeNode<BoolConstant>(std::move(loc), WType::boolType());
	node->value = value;
	return node;
}

// true/false shorthands.
inline std::shared_ptr<BoolConstant> makeTrue(SourceLocation loc)
{
	return makeBoolConstant(true, std::move(loc));
}
inline std::shared_ptr<BoolConstant> makeFalse(SourceLocation loc)
{
	return makeBoolConstant(false, std::move(loc));
}

struct BytesConstant: Expression
{
	std::string nodeType() const override { return "BytesConstant"; }
	std::vector<uint8_t> value;
	BytesEncoding encoding = BytesEncoding::Unknown;
};

// encoding defaults to Base16; pass Utf8 + boxKeyType/stateKeyType for name-as-key.
inline std::shared_ptr<BytesConstant> makeBytesConstant(
	std::vector<uint8_t> value,
	SourceLocation loc,
	BytesEncoding encoding = BytesEncoding::Base16,
	WType const* wtype = WType::bytesType())
{
	auto node = makeNode<BytesConstant>(std::move(loc), wtype);
	node->encoding = encoding;
	node->value = std::move(value);
	return node;
}

// Utf8 variant for names-as-byte-keys (state/box keys, selector sigs, etc).
inline std::shared_ptr<BytesConstant> makeUtf8BytesConstant(
	std::string const& str,
	SourceLocation loc,
	WType const* wtype = WType::bytesType())
{
	return makeBytesConstant(
		std::vector<uint8_t>(str.begin(), str.end()),
		std::move(loc),
		BytesEncoding::Utf8,
		wtype);
}

struct StringConstant: Expression
{
	std::string nodeType() const override { return "StringConstant"; }
	std::string value;
};

inline std::shared_ptr<StringConstant> makeStringConstant(
	std::string value, SourceLocation loc)
{
	auto node = makeNode<StringConstant>(std::move(loc), WType::stringType());
	node->value = std::move(value);
	return node;
}

struct VoidConstant: Expression
{
	std::string nodeType() const override { return "VoidConstant"; }
};

// void value (unit type). Always typed voidType().
inline std::shared_ptr<VoidConstant> makeVoidConstant(SourceLocation loc)
{
	return makeNode<VoidConstant>(std::move(loc), WType::voidType());
}

struct VarExpression: Expression
{
	std::string nodeType() const override { return "VarExpression"; }
	std::string name;
	/// The uint64 value is below 2^maxBits where this reference was made
	/// (builder-side fact for maxUInt64Bits; not serialized).
	std::optional<int> maxBits;
	/// The generated local this reference was made from (Local); 0 for a reference made from a spelled name: a
	/// source variable, a parameter, a local found again by its name. Not serialized.
	unsigned long long identity = 0;
};

// Variable reference by name.
inline std::shared_ptr<VarExpression> makeVarExpression(
	std::string name,
	WType const* wtype,
	SourceLocation loc)
{
	auto node = makeNode<VarExpression>(std::move(loc), wtype);
	node->name = std::move(name);
	return node;
}

/// A generated local: made once, then read and assigned through this handle, so its name is spelled in one place
/// and each reference carries the identity the name was made for. Two generated locals of one function with one
/// name are a builder bug, which the type check reports (awst/TypeCheck). The name is the one NameGen::local
/// gives.
class Local
{
public:
	/// A new local of `_type`, named `_prefix` (marked, without its leading underscores) and the next value of
	/// counter `_key` (plus `_offset`).
	static Local fresh(std::string_view _prefix, std::string const& _key, WType const* _type, int _offset = 0)
	{
		return Local(NameGen::local(_prefix, _key, _offset), _type);
	}
	std::string const& name() const { return m_name; }
	WType const* type() const { return m_type; }
	/// A reference to the local: its value where read, the destination where assigned.
	std::shared_ptr<VarExpression> at(SourceLocation _loc) const
	{
		auto node = makeVarExpression(m_name, m_type, std::move(_loc));
		node->identity = m_identity;
		return node;
	}

private:
	Local(std::string _name, WType const* _type):
		m_name(std::move(_name)), m_type(_type), m_identity(NameGen::nextIdentity()) {}
	std::string m_name;
	WType const* m_type;
	unsigned long long m_identity;
};

struct UInt64BinaryOperation: Expression
{
	std::string nodeType() const override { return "UInt64BinaryOperation"; }
	std::shared_ptr<Expression> left;
	UInt64BinaryOperator op;
	std::shared_ptr<Expression> right;
};

// wtype is uint64Type().
inline std::shared_ptr<UInt64BinaryOperation> makeUInt64BinOp(
	std::shared_ptr<Expression> left,
	UInt64BinaryOperator op,
	std::shared_ptr<Expression> right,
	SourceLocation loc)
{
	auto node = makeNode<UInt64BinaryOperation>(std::move(loc), WType::uint64Type());
	node->left = std::move(left);
	node->op = op;
	node->right = std::move(right);
	return node;
}

struct BigUIntBinaryOperation: Expression
{
	std::string nodeType() const override { return "BigUIntBinaryOperation"; }
	std::shared_ptr<Expression> left;
	BigUIntBinaryOperator op;
	std::shared_ptr<Expression> right;
};

// wtype is biguintType().
inline std::shared_ptr<BigUIntBinaryOperation> makeBigUIntBinOp(
	std::shared_ptr<Expression> left,
	BigUIntBinaryOperator op,
	std::shared_ptr<Expression> right,
	SourceLocation loc)
{
	auto node = makeNode<BigUIntBinaryOperation>(std::move(loc), WType::biguintType());
	node->left = std::move(left);
	node->op = op;
	node->right = std::move(right);
	return node;
}

struct BytesBinaryOperation: Expression
{
	std::string nodeType() const override { return "BytesBinaryOperation"; }
	std::shared_ptr<Expression> left;
	BytesBinaryOperator op;
	std::shared_ptr<Expression> right;
};

inline std::shared_ptr<BytesBinaryOperation> makeBytesBinOp(
	std::shared_ptr<Expression> left,
	BytesBinaryOperator op,
	std::shared_ptr<Expression> right,
	SourceLocation loc)
{
	auto node = makeNode<BytesBinaryOperation>(std::move(loc), WType::bytesType());
	node->left = std::move(left);
	node->op = op;
	node->right = std::move(right);
	return node;
}

enum class BytesUnaryOperator
{
	BitInvert
};

struct BytesUnaryOperation: Expression
{
	std::string nodeType() const override { return "BytesUnaryOperation"; }
	std::shared_ptr<Expression> expr;
	BytesUnaryOperator op;
};

inline std::shared_ptr<BytesUnaryOperation> makeBitInvert(
	std::shared_ptr<Expression> expr, WType const* wtype, SourceLocation loc)
{
	auto node = makeNode<BytesUnaryOperation>(std::move(loc), wtype);
	node->op = BytesUnaryOperator::BitInvert;
	node->expr = std::move(expr);
	return node;
}

struct NumericComparisonExpression: Expression
{
	std::string nodeType() const override { return "NumericComparisonExpression"; }
	std::shared_ptr<Expression> lhs;
	NumericComparison op;
	std::shared_ptr<Expression> rhs;
};

// wtype is boolType().
inline std::shared_ptr<NumericComparisonExpression> makeNumericCompare(
	std::shared_ptr<Expression> lhs,
	NumericComparison op,
	std::shared_ptr<Expression> rhs,
	SourceLocation loc)
{
	auto node = makeNode<NumericComparisonExpression>(std::move(loc), WType::boolType());
	node->lhs = std::move(lhs);
	node->op = op;
	node->rhs = std::move(rhs);
	return node;
}

struct BytesComparisonExpression: Expression
{
	std::string nodeType() const override { return "BytesComparisonExpression"; }
	std::shared_ptr<Expression> lhs;
	EqualityComparison op;
	std::shared_ptr<Expression> rhs;
};

// wtype is boolType().
inline std::shared_ptr<BytesComparisonExpression> makeBytesComparison(
	std::shared_ptr<Expression> lhs,
	EqualityComparison op,
	std::shared_ptr<Expression> rhs,
	SourceLocation loc)
{
	auto node = makeNode<BytesComparisonExpression>(std::move(loc), WType::boolType());
	node->lhs = std::move(lhs);
	node->op = op;
	node->rhs = std::move(rhs);
	return node;
}

struct BooleanBinaryOperation: Expression
{
	std::string nodeType() const override { return "BooleanBinaryOperation"; }
	std::shared_ptr<Expression> left;
	BinaryBooleanOperator op;
	std::shared_ptr<Expression> right;
};

// bool AND/OR. Result type is bool.
inline std::shared_ptr<BooleanBinaryOperation> makeBoolBinOp(
	std::shared_ptr<Expression> left, BinaryBooleanOperator op,
	std::shared_ptr<Expression> right, SourceLocation loc)
{
	auto node = makeNode<BooleanBinaryOperation>(std::move(loc), WType::boolType());
	node->left = std::move(left);
	node->op = op;
	node->right = std::move(right);
	return node;
}

struct Not: Expression
{
	std::string nodeType() const override { return "Not"; }
	std::shared_ptr<Expression> expr;
};

// Logical-not. Result type is bool.
inline std::shared_ptr<Not> makeNot(
	std::shared_ptr<Expression> expr, SourceLocation loc)
{
	auto node = makeNode<Not>(std::move(loc), WType::boolType());
	node->expr = std::move(expr);
	return node;
}

struct AssertExpression: Expression
{
	std::string nodeType() const override { return "AssertExpression"; }
	std::shared_ptr<Expression> condition;
	std::optional<std::string> errorMessage;
	// Maps to puya's AssertExpression.explicit (default true). Set false on
	// asserts synthesized as the failure half of a revert-payload lowering
	// (the log carries the user-visible contract): puya's TEAL optimizer may
	// soundly strip such an assert when it is unreachable (e.g. downstream
	// of a call to a never-returning assembly-halt function), and its
	// explicit-check accounting would otherwise hard-error on the removal.
	bool isExplicit = true;
};

// wtype is voidType().
inline std::shared_ptr<AssertExpression> makeAssert(
	std::shared_ptr<Expression> condition,
	SourceLocation loc,
	std::optional<std::string> errorMessage = std::nullopt)
{
	auto node = makeNode<AssertExpression>(std::move(loc), WType::voidType());
	node->condition = std::move(condition);
	node->errorMessage = std::move(errorMessage);
	return node;
}

struct AssignmentExpression: Expression
{
	std::string nodeType() const override { return "AssignmentExpression"; }
	std::shared_ptr<Expression> target;
	std::shared_ptr<Expression> value;
};

/// True for constant nodes (IntegerConstant … AddressConstant). Assigning
/// INTO a constant is never meaningful — it means an lvalue path gave up and
/// returned a placeholder; puya rejects such AWST with an unreadable
/// "deserialization failed" (constants aren't in its Lvalue union), and a
/// permissive shape would silently drop the store. The assignment factories
/// fail loud at creation instead — one guard covers every producing path.
/// Defined at the bottom of this header (MethodConstant/AddressConstant are
/// declared after the factories).
inline bool isConstantExpression(Expression const* _e);
/// True for the nodes Puya accepts as the target of an assignment: a variable, a member, an element, a tuple
/// of them, a storage place. Any other target ends in Puya's "deserialization failed".
inline bool isAssignableExpression(Expression const* _e);

inline void checkAssignableTarget(
	Expression const* _target, SourceLocation const& _loc)
{
	if (isConstantExpression(_target))
		Logger::instance().error(
			"assignment target lowered to a constant — this write would be "
			"silently dropped. The left-hand side uses a construct the "
			"compiler could not resolve to a writable location (look for a "
			"preceding 'unsupported member access' warning).", _loc);
	else if (_target && !isAssignableExpression(_target))
		Logger::instance().internalError("the target of an assignment is a " + _target->nodeType()
			+ ", which is not a place", _loc);
}

// wtype defaults to target->wtype; pass explicit wtype for tuple LHS or library writes.
inline std::shared_ptr<AssignmentExpression> makeAssignmentExpression(
	std::shared_ptr<Expression> target,
	std::shared_ptr<Expression> value,
	SourceLocation loc,
	WType const* wtype = nullptr)
{
	if (!wtype && target) wtype = target->wtype;
	auto node = makeNode<AssignmentExpression>(std::move(loc), wtype);
	node->target = std::move(target);
	node->value = std::move(value);
	checkAssignableTarget(node->target.get(), node->sourceLocation);
	return node;
}

struct ConditionalExpression: Expression
{
	std::string nodeType() const override { return "ConditionalExpression"; }
	std::shared_ptr<Expression> condition;
	std::shared_ptr<Expression> trueExpr;
	std::shared_ptr<Expression> falseExpr;
};

struct SubroutineCallExpression: Expression
{
	std::string nodeType() const override { return "SubroutineCallExpression"; }
	SubroutineTarget target;
	std::vector<CallArg> args;
	/// Exact byte width of every result, when the callee guarantees one
	/// (builder-side fact for staticByteWidth; not serialized).
	std::optional<int> resultWidth;
};

// Construct a SubroutineCallExpression (no args; caller appends to `args`).
inline std::shared_ptr<SubroutineCallExpression> makeSubroutineCall(
	SubroutineTarget target,
	WType const* returnType,
	SourceLocation loc)
{
	auto node = makeNode<SubroutineCallExpression>(std::move(loc), returnType);
	node->target = std::move(target);
	return node;
}

/// A call with its arguments in order: `{"name", value}` or `{std::nullopt, value}`.
inline std::shared_ptr<SubroutineCallExpression> makeSubroutineCall(
	SubroutineTarget target,
	WType const* returnType,
	SourceLocation loc,
	std::vector<CallArg> args)
{
	auto node = makeSubroutineCall(std::move(target), returnType, std::move(loc));
	node->args = std::move(args);
	return node;
}

// The SubroutineID a subroutine call targets, else null.
inline SubroutineID const* subroutineIdOf(Expression const& expr)
{
	auto const* call = dynamic_cast<SubroutineCallExpression const*>(&expr);
	return call ? std::get_if<SubroutineID>(&call->target) : nullptr;
}
inline SubroutineID* subroutineIdOf(Expression& expr)
{
	auto* call = dynamic_cast<SubroutineCallExpression*>(&expr);
	return call ? std::get_if<SubroutineID>(&call->target) : nullptr;
}

// Append a named CallArg to args.
inline void pushCallArg(
	std::vector<CallArg>& args,
	std::string name,
	std::shared_ptr<Expression> value)
{
	CallArg ca;
	ca.name = std::move(name);
	ca.value = std::move(value);
	args.push_back(std::move(ca));
}

// Append an unnamed (positional) CallArg.
inline void pushCallArg(
	std::vector<CallArg>& args,
	std::shared_ptr<Expression> value)
{
	CallArg ca;
	ca.value = std::move(value);
	args.push_back(std::move(ca));
}

struct IntrinsicCall: Expression
{
	std::string nodeType() const override { return "IntrinsicCall"; }
	std::string opCode;
	std::vector<std::variant<std::string, int>> immediates;
	std::vector<std::shared_ptr<Expression>> stackArgs;
	/// Exact byte width of the result when the builder guarantees one the
	/// operands do not show (builder-side fact for staticByteWidth; not serialized).
	std::optional<int> resultWidth;
};

// Construct an IntrinsicCall (no args; caller appends stackArgs/immediates).
inline std::shared_ptr<IntrinsicCall> makeIntrinsicCall(
	std::string opCode,
	WType const* wtype,
	SourceLocation loc)
{
	auto node = makeNode<IntrinsicCall>(std::move(loc), wtype);
	node->opCode = std::move(opCode);
	return node;
}

// Same with the immediates and stack args given up front (operand order).
// initializer_list, not vector: `{int}` would also match vector's size ctor
// and make the two overloads ambiguous.
inline std::shared_ptr<IntrinsicCall> makeIntrinsicCall(
	std::string opCode,
	WType const* wtype,
	SourceLocation loc,
	std::initializer_list<std::variant<std::string, int>> immediates,
	std::initializer_list<std::shared_ptr<Expression>> stackArgs = {})
{
	auto node = makeIntrinsicCall(std::move(opCode), wtype, std::move(loc));
	node->immediates = immediates;
	node->stackArgs = stackArgs;
	return node;
}

// Same, stack args only.
inline std::shared_ptr<IntrinsicCall> makeIntrinsicCall(
	std::string opCode,
	WType const* wtype,
	SourceLocation loc,
	std::initializer_list<std::shared_ptr<Expression>> stackArgs)
{
	return makeIntrinsicCall(std::move(opCode), wtype, std::move(loc), {}, stackArgs);
}

// `itob(uint64Expr)` → 8-byte big-endian bytes.
inline std::shared_ptr<IntrinsicCall> makeItob(
	std::shared_ptr<Expression> uint64Expr, SourceLocation loc)
{
	return makeIntrinsicCall("itob", WType::bytesType(), std::move(loc), {std::move(uint64Expr)});
}

// `btoi(bytesExpr)` → uint64 (bytesExpr must be ≤8 bytes).
inline std::shared_ptr<IntrinsicCall> makeBtoi(
	std::shared_ptr<Expression> bytesExpr, SourceLocation loc)
{
	return makeIntrinsicCall("btoi", WType::uint64Type(), std::move(loc), {std::move(bytesExpr)});
}

// `len(bytesExpr)` → uint64.
inline std::shared_ptr<IntrinsicCall> makeLen(
	std::shared_ptr<Expression> bytesExpr, SourceLocation loc)
{
	return makeIntrinsicCall("len", WType::uint64Type(), std::move(loc), {std::move(bytesExpr)});
}

// `concat(left, right)` → bytes. Two-arg form; callers wanting N-way concat
// should chain or use a dedicated helper.
inline std::shared_ptr<IntrinsicCall> makeConcat(
	std::shared_ptr<Expression> left,
	std::shared_ptr<Expression> right,
	SourceLocation loc)
{
	return makeIntrinsicCall(
		"concat", WType::bytesType(), std::move(loc), {std::move(left), std::move(right)});
}

// `global <field>` — read a global field (e.g. "CurrentApplicationID", "LatestTimestamp").
inline std::shared_ptr<IntrinsicCall> makeGlobal(
	std::string field, WType const* wtype, SourceLocation loc)
{
	return makeIntrinsicCall("global", wtype, std::move(loc), {std::move(field)});
}

// `txn <field>` — read current-transaction field.
inline std::shared_ptr<IntrinsicCall> makeTxn(
	std::string field, WType const* wtype, SourceLocation loc)
{
	return makeIntrinsicCall("txn", wtype, std::move(loc), {std::move(field)});
}

// `txna ApplicationArgs <i>` — read app arg as bytes.
inline std::shared_ptr<IntrinsicCall> makeAppArg(int i, SourceLocation loc)
{
	return makeIntrinsicCall("txna", WType::bytesType(), std::move(loc), {std::string("ApplicationArgs"), i});
}

// `itxn <field>` — read a field of the most recent inner txn (e.g. "LastLog").
inline std::shared_ptr<IntrinsicCall> makeItxn(
	std::string field, WType const* wtype, SourceLocation loc)
{
	return makeIntrinsicCall("itxn", wtype, std::move(loc), {std::move(field)});
}

// `block <field> <roundExpr>` — read a past-block field (BlkSeed, BlkTimestamp);
// round is a stack arg, not an immediate.
inline std::shared_ptr<IntrinsicCall> makeBlock(
	std::string field, std::shared_ptr<Expression> roundExpr,
	WType const* wtype, SourceLocation loc)
{
	return makeIntrinsicCall(
		"block", wtype, std::move(loc), {std::move(field)}, {std::move(roundExpr)});
}

// `app_params_get <field> <appId>` → (value, exists) tuple.
inline std::shared_ptr<IntrinsicCall> makeAppParamsGet(
	std::string field, std::shared_ptr<Expression> appId,
	WType const* tupleType, SourceLocation loc)
{
	return makeIntrinsicCall(
		"app_params_get", tupleType, std::move(loc), {std::move(field)}, {std::move(appId)});
}

// `gtxns <field> <groupIdx>` — read a group txn field by index.
inline std::shared_ptr<IntrinsicCall> makeGtxns(
	std::string field, std::shared_ptr<Expression> groupIdx,
	WType const* wtype, SourceLocation loc)
{
	return makeIntrinsicCall(
		"gtxns", wtype, std::move(loc), {std::move(field)}, {std::move(groupIdx)});
}

// `load <slot>` → bytes. Used for EVM memory / transient-storage blobs.
inline std::shared_ptr<IntrinsicCall> makeLoadSlot(
	int slot, SourceLocation loc)
{
	return makeIntrinsicCall("load", WType::bytesType(), std::move(loc), {slot});
}

// `store <slot> <value>` — write to a scratch slot.
inline std::shared_ptr<IntrinsicCall> makeStoreSlot(
	int slot, std::shared_ptr<Expression> value, SourceLocation loc)
{
	return makeIntrinsicCall(
		"store", WType::voidType(), std::move(loc), {slot}, {std::move(value)});
}

// `box_replace key offset value` → void. Overwrites len(value) bytes at `offset`
// (box must exist and be large enough). The offset-addressed write counterpart of
// box_extract — the storage-handle leaf write for the reference model.
inline std::shared_ptr<IntrinsicCall> makeBoxReplace(
	std::shared_ptr<Expression> key,
	std::shared_ptr<Expression> offset,
	std::shared_ptr<Expression> value,
	SourceLocation loc)
{
	return makeIntrinsicCall(
		"box_replace", WType::voidType(), std::move(loc),
		{std::move(key), std::move(offset), std::move(value)});
}

// `app_global_put key value` — write to a global state slot.
inline std::shared_ptr<IntrinsicCall> makeAppGlobalPut(
	std::shared_ptr<Expression> key,
	std::shared_ptr<Expression> value,
	SourceLocation loc)
{
	return makeIntrinsicCall(
		"app_global_put", WType::voidType(), std::move(loc), {std::move(key), std::move(value)});
}

// Wrap expr in a SingleEvaluation (unique id); pure leaves pass through.
// Declared here (defined below) so byte-shuffling helpers can use it.
inline std::shared_ptr<Expression> makeEvalOnce(
	std::shared_ptr<Expression> expr, SourceLocation loc);

// `extract <offset> <length>; <bytesExpr>` — 2-immediate form for constant
// offset/length; stack arg is the source bytes expression.
//
// AVM gotcha: length==0 means "to end of source", NOT zero bytes.
// makeExtract(x, N, 0) strips the first N bytes. Use makeExtract3 for
// non-constant length.
//
// Both immediates are uint8: an offset or length above 255 cannot be encoded
// (puya rejects "invalid immediate"), so those take `extract3` with the
// constants on the stack instead (to-the-end keeps its meaning via len).
inline std::shared_ptr<IntrinsicCall> makeExtract(
	std::shared_ptr<Expression> bytesExpr,
	int offset, int length,
	SourceLocation loc)
{
	if (offset > 255 || length > 255)
	{
		auto u64 = [&](int v) { return makeIntegerConstant(static_cast<uint64_t>(v), loc); };
		if (length > 0)
			return makeIntrinsicCall("extract3", WType::bytesType(), loc, {},
				{std::move(bytesExpr), u64(offset), u64(length)});
		// To the end: len - offset, which fails (as `extract` does) past the end.
		auto source = makeEvalOnce(std::move(bytesExpr), loc);
		auto rest = makeUInt64BinOp(makeLen(source, loc), UInt64BinaryOperator::Sub, u64(offset), loc);
		return makeIntrinsicCall("extract3", WType::bytesType(), loc, {}, {source, u64(offset), std::move(rest)});
	}
	return makeIntrinsicCall(
		"extract", WType::bytesType(), std::move(loc), {offset, length}, {std::move(bytesExpr)});
}

/// Byte width evident from the type or a byte-preserving expression, else nullopt.
inline std::optional<int> staticByteWidth(Expression const& value);
inline std::optional<int> maxByteWidth(Expression const& value);
/// A uint64 value is provably below 2^n (structural facts only), else nullopt.
inline std::optional<int> maxUInt64Bits(Expression const& value);

// Last n bytes of bytesExpr: extract3(bytesExpr, len-n, n).
// bytesExpr is referenced twice — wrap in makeEvalOnce if side-effecting
// (puya has no general AST-identity dedup; SingleEvaluation is the only mechanism).
inline std::shared_ptr<Expression> makeExtractLastN(
	std::shared_ptr<Expression> bytesExpr,
	int n,
	SourceLocation loc)
{
	if (auto const width = staticByteWidth(*bytesExpr); width && *width >= n)
	{
		if (*width == n) return bytesExpr;
		// extract3 handles zero lengths and offsets beyond the immediate range.
		return makeIntrinsicCall("extract3", WType::bytesType(), loc,
			{std::move(bytesExpr), makeIntegerConstant(*width - n, loc), makeIntegerConstant(n, loc)});
	}
	bytesExpr = makeEvalOnce(std::move(bytesExpr), loc);
	auto nStr = std::to_string(n);
	auto lenCall = makeLen(bytesExpr, loc);
	auto nConstOffset = makeIntegerConstant(nStr, loc);
	auto offset = makeUInt64BinOp(
		std::move(lenCall), UInt64BinaryOperator::Sub, std::move(nConstOffset), loc);
	auto nConstWidth = makeIntegerConstant(std::move(nStr), loc);
	return makeIntrinsicCall("extract3", WType::bytesType(), std::move(loc),
		{bytesExpr, std::move(offset), std::move(nConstWidth)});
}

// `setbit(bytes, bitIdx, value)` → bytes with bit set/cleared.
inline std::shared_ptr<IntrinsicCall> makeSetbit(
	std::shared_ptr<Expression> bytes,
	std::shared_ptr<Expression> bitIdx,
	std::shared_ptr<Expression> value,
	SourceLocation loc)
{
	return makeIntrinsicCall(
		"setbit", WType::bytesType(), std::move(loc),
		{std::move(bytes), std::move(bitIdx), std::move(value)});
}

// `getbit(bytes, bitIdx)` → uint64 (0 or 1).
inline std::shared_ptr<IntrinsicCall> makeGetbit(
	std::shared_ptr<Expression> bytes,
	std::shared_ptr<Expression> bitIdx,
	SourceLocation loc)
{
	return makeIntrinsicCall(
		"getbit", WType::uint64Type(), std::move(loc), {std::move(bytes), std::move(bitIdx)});
}

// `extract_uint16(bytes, offset)` → uint64 (ARC4 length prefix reads).
inline std::shared_ptr<IntrinsicCall> makeExtractUInt16(
	std::shared_ptr<Expression> bytes,
	std::shared_ptr<Expression> offset,
	SourceLocation loc)
{
	return makeIntrinsicCall(
		"extract_uint16", WType::uint64Type(), std::move(loc), {std::move(bytes), std::move(offset)});
}

// `extract3(bytes, offset, length)` → bytes slice.
inline std::shared_ptr<IntrinsicCall> makeExtract3(
	std::shared_ptr<Expression> bytes,
	std::shared_ptr<Expression> offset,
	std::shared_ptr<Expression> length,
	SourceLocation loc,
	WType const* wtype = nullptr)
{
	return makeIntrinsicCall(
		"extract3", wtype ? wtype : WType::bytesType(), std::move(loc),
		{std::move(bytes), std::move(offset), std::move(length)});
}

// 2-byte big-endian (ARC4 uint16) encoding: extract3(itob(value), 6, 2).
inline std::shared_ptr<Expression> makeUInt16Bytes(
	std::shared_ptr<Expression> value, SourceLocation loc)
{
	auto itob = makeItob(std::move(value), loc);
	return makeExtract3(
		std::move(itob),
		makeIntegerConstant("6", loc),
		makeIntegerConstant("2", loc),
		loc);
}


// `replace3(bytes, offset, replacement)` → bytes with replacement overlaid at offset.
inline std::shared_ptr<IntrinsicCall> makeReplace3(
	std::shared_ptr<Expression> bytes,
	std::shared_ptr<Expression> offset,
	std::shared_ptr<Expression> replacement,
	SourceLocation loc)
{
	return makeIntrinsicCall(
		"replace3", WType::bytesType(), std::move(loc),
		{std::move(bytes), std::move(offset), std::move(replacement)});
}

// `bzero(count)` → `count` zero bytes, with a runtime-evaluated count.
inline std::shared_ptr<IntrinsicCall> makeBzero(
	std::shared_ptr<Expression> count, SourceLocation loc)
{
	return makeIntrinsicCall("bzero", WType::bytesType(), std::move(loc), {std::move(count)});
}

// `bzero(count)` → `count` zero bytes, with a compile-time-constant count.
inline std::shared_ptr<IntrinsicCall> makeBzero(int count, SourceLocation loc)
{
	auto countExpr = makeIntegerConstant(static_cast<uint64_t>(count), loc);
	return makeBzero(std::move(countExpr), std::move(loc));
}

// Right-pad a bytes value with zeros to the next 32-byte multiple — the
// EVM-ABI word-alignment write. Exact padding via bzero((32 - len%32) % 32);
// the canonical bridge for ARC4→EVM tail framing (the read-side partners
// are makeWord32ToUInt64 and makeExtractUInt16).
//
// Caution: references `bytes` twice (len + concat) — makeEvalOnce if side-effecting.
inline std::shared_ptr<Expression> makeRightPadTo32Multiple(
	std::shared_ptr<Expression> bytes, SourceLocation loc)
{
	auto lenCall = makeLen(bytes, loc);
	auto modPart = makeUInt64BinOp(
		std::move(lenCall), UInt64BinaryOperator::Mod,
		makeIntegerConstant("32", loc), loc);
	auto sub = makeUInt64BinOp(
		makeIntegerConstant("32", loc), UInt64BinaryOperator::Sub,
		std::move(modPart), loc);
	auto pad = makeUInt64BinOp(
		std::move(sub), UInt64BinaryOperator::Mod,
		makeIntegerConstant("32", loc), loc);
	auto bz = makeBzero(std::move(pad), loc);
	return makeConcat(std::move(bytes), std::move(bz), loc);
}

// `concat(bzero(padBytes), value)` — zero-extend `value` on the left to
// produce a `padBytes + len(value)` byte result.
inline std::shared_ptr<IntrinsicCall> makeLeftPad(
	std::shared_ptr<Expression> value, int padBytes, SourceLocation loc)
{
	auto pad = makeBzero(padBytes, loc);
	return makeConcat(std::move(pad), std::move(value), std::move(loc));
}

// `concat(value, bzero(padBytes))` — zero-extend `value` on the right.
inline std::shared_ptr<IntrinsicCall> makeRightPad(
	std::shared_ptr<Expression> value, int padBytes, SourceLocation loc)
{
	auto pad = makeBzero(padBytes, loc);
	return makeConcat(std::move(value), std::move(pad), std::move(loc));
}

// `b|(bzero(n), value)` — zero-extend to at least n bytes.
// Unlike makeLeftPad (+n always) and makeLeftPadToN (trim to exactly n),
// this is a no-op for values already ≥n bytes.
inline std::shared_ptr<IntrinsicCall> makeZeroExtendToN(
	std::shared_ptr<Expression> value, int n, SourceLocation loc)
{
	auto pad = makeBzero(n, loc);
	return makeIntrinsicCall("b|", WType::bytesType(), std::move(loc), {std::move(pad), std::move(value)});
}

// Zero-extend or truncate to exactly n bytes, retaining the low bytes.
inline std::shared_ptr<Expression> makeLeftPadToN(
	std::shared_ptr<Expression> value, int n, SourceLocation loc)
{
	if (auto const width = staticByteWidth(*value))
		return *width < n ? makeLeftPad(std::move(value), n - *width, loc)
			: makeExtractLastN(std::move(value), n, loc);
	// At most n bytes: zero-extending is enough, nothing to trim.
	if (auto const width = maxByteWidth(*value); width && *width <= n)
		return makeZeroExtendToN(std::move(value), n, loc);
	return makeExtractLastN(makeLeftPad(std::move(value), n, loc), n, loc);
}

// `keccak256(bytes)` → 32-byte hash.
inline std::shared_ptr<IntrinsicCall> makeKeccak256(
	std::shared_ptr<Expression> input, SourceLocation loc)
{
	return makeIntrinsicCall("keccak256", WType::bytesType(), std::move(loc), {std::move(input)});
}

// `condition ? trueExpr : falseExpr`.
inline std::shared_ptr<ConditionalExpression> makeConditional(
	std::shared_ptr<Expression> condition,
	std::shared_ptr<Expression> trueExpr,
	std::shared_ptr<Expression> falseExpr,
	WType const* wtype,
	SourceLocation loc)
{
	auto node = makeNode<ConditionalExpression>(std::move(loc), wtype);
	node->condition = std::move(condition);
	node->trueExpr = std::move(trueExpr);
	node->falseExpr = std::move(falseExpr);
	return node;
}

struct FieldExpression: Expression
{
	std::string nodeType() const override { return "FieldExpression"; }
	std::shared_ptr<Expression> base;
	std::string name;
};

struct IndexExpression: Expression
{
	std::string nodeType() const override { return "IndexExpression"; }
	std::shared_ptr<Expression> base;
	std::shared_ptr<Expression> index;
};

struct TupleExpression: Expression
{
	std::string nodeType() const override { return "TupleExpression"; }
	std::vector<std::shared_ptr<Expression>> items;
};

// Empty TupleExpression with location and wtype set; caller fills items.
inline std::shared_ptr<TupleExpression> makeTupleExpression(
	WType const* wtype, SourceLocation loc)
{
	return makeNode<TupleExpression>(std::move(loc), wtype);
}
inline std::shared_ptr<TupleExpression> makeTupleExpression(
	WType const* wtype, SourceLocation loc, std::vector<std::shared_ptr<Expression>> items)
{
	auto tuple = makeTupleExpression(wtype, std::move(loc));
	tuple->items = std::move(items);
	return tuple;
}

struct TupleItemExpression: Expression
{
	std::string nodeType() const override { return "TupleItemExpression"; }
	std::shared_ptr<Expression> base;
	int index = 0;
};

// `base.name` member access on a struct-typed expression.
inline std::shared_ptr<FieldExpression> makeFieldExpression(
	std::shared_ptr<Expression> base, std::string name,
	WType const* wtype, SourceLocation loc)
{
	auto node = makeNode<FieldExpression>(std::move(loc), wtype);
	node->base = std::move(base);
	node->name = std::move(name);
	return node;
}

// `base[index]` indexed access — for arrays, mappings, etc.
inline std::shared_ptr<IndexExpression> makeIndexExpression(
	std::shared_ptr<Expression> base, std::shared_ptr<Expression> index,
	WType const* wtype, SourceLocation loc)
{
	auto node = makeNode<IndexExpression>(std::move(loc), wtype);
	node->base = std::move(base);
	node->index = std::move(index);
	return node;
}

// `tuple.N` element access on a WTuple-typed expression.
inline std::shared_ptr<TupleItemExpression> makeTupleItem(
	std::shared_ptr<Expression> base, int index,
	WType const* wtype, SourceLocation loc)
{
	auto node = makeNode<TupleItemExpression>(std::move(loc), wtype);
	node->base = std::move(base);
	node->index = index;
	return node;
}

struct ARC4Encode: Expression
{
	std::string nodeType() const override { return "ARC4Encode"; }
	std::shared_ptr<Expression> value;
};

struct ARC4Decode: Expression
{
	std::string nodeType() const override { return "ARC4Decode"; }
	std::shared_ptr<Expression> value;
};

// Wrap an expression in an ARC4Encode. Defined after the reinterpret-cast helpers
// it needs for the signed sub-word path (see makeARC4Encode below).

// Wrap an expression in an ARC4Decode (ARC4-encoded bytes → native).
inline std::shared_ptr<ARC4Decode> makeARC4Decode(
	std::shared_ptr<Expression> value, WType const* wtype, SourceLocation loc)
{
	auto node = makeNode<ARC4Decode>(std::move(loc), wtype);
	node->value = std::move(value);
	return node;
}

struct ARC4FromBytes: Expression
{
	std::string nodeType() const override { return "ARC4FromBytes"; }
	std::shared_ptr<Expression> value;
	bool validate = false;
};

inline std::shared_ptr<ARC4FromBytes> makeARC4FromBytes(
	std::shared_ptr<Expression> value, WType const* wtype, SourceLocation loc, bool validate = false)
{
	auto node = makeNode<ARC4FromBytes>(std::move(loc), wtype);
	node->value = std::move(value);
	node->validate = validate;
	return node;
}

struct ARC4Router: Expression
{
	std::string nodeType() const override { return "ARC4Router"; }
};

inline std::shared_ptr<ARC4Router> makeARC4Router(WType const* wtype, SourceLocation loc)
{
	return makeNode<ARC4Router>(std::move(loc), wtype);
}

struct ReinterpretCast: Expression
{
	std::string nodeType() const override { return "ReinterpretCast"; }
	std::shared_ptr<Expression> expr;
};

// Construct a ReinterpretCast that bit-reinterprets `expr` as `targetType`.
inline std::shared_ptr<ReinterpretCast> makeReinterpretCast(
	std::shared_ptr<Expression> expr,
	WType const* targetType,
	SourceLocation loc)
{
	auto node = makeNode<ReinterpretCast>(std::move(loc), targetType);
	node->expr = std::move(expr);
	return node;
}

// Reinterpret-cast shorthands (aliases for makeReinterpretCast(value, <type>, loc)).
inline std::shared_ptr<ReinterpretCast> makeAsBytes(
	std::shared_ptr<Expression> expr, SourceLocation loc)
{
	return makeReinterpretCast(std::move(expr), WType::bytesType(), std::move(loc));
}

/// `expr` as bytes: cast only when it is not bytes already.
inline std::shared_ptr<Expression> makeAsBytesIfNeeded(std::shared_ptr<Expression> expr, SourceLocation loc)
{
	if (expr->wtype == WType::bytesType()) return expr;
	return makeAsBytes(std::move(expr), std::move(loc));
}

/// A uint64 as its 32-byte big-endian EVM word.
inline std::shared_ptr<IntrinsicCall> makeUInt64Word(std::shared_ptr<Expression> value, SourceLocation loc)
{
	return makeLeftPad(makeItob(std::move(value), loc), 24, loc);
}

/// The low `n` bytes of a byte string or biguint (zero-extended when shorter).
inline std::shared_ptr<Expression> makeLowBytes(std::shared_ptr<Expression> value, int n, SourceLocation loc)
{
	return makeLeftPadToN(makeAsBytes(std::move(value), loc), n, loc);
}

/// A byte string or biguint as exactly 32 bytes (low bytes kept).
inline std::shared_ptr<Expression> makeWord32(std::shared_ptr<Expression> value, SourceLocation loc)
{
	return makeLowBytes(std::move(value), 32, loc);
}
inline std::shared_ptr<ReinterpretCast> makeAsBiguint(
	std::shared_ptr<Expression> expr, SourceLocation loc)
{
	return makeReinterpretCast(std::move(expr), WType::biguintType(), std::move(loc));
}
inline std::shared_ptr<ReinterpretCast> makeAsAccount(
	std::shared_ptr<Expression> expr, SourceLocation loc)
{
	return makeReinterpretCast(std::move(expr), WType::accountType(), std::move(loc));
}
inline std::shared_ptr<ReinterpretCast> makeAsApplication(
	std::shared_ptr<Expression> expr, SourceLocation loc)
{
	return makeReinterpretCast(std::move(expr), WType::applicationType(), std::move(loc));
}
inline std::shared_ptr<ReinterpretCast> makeAsUInt64(
	std::shared_ptr<Expression> expr, SourceLocation loc)
{
	return makeReinterpretCast(std::move(expr), WType::uint64Type(), std::move(loc));
}

// ARC4Encode wrapper. Signed sub-word int (arc4.intN) from uint64: puya rejects
// uint64→arc4.intN directly; convert to biguint first (itob→reinterpret).
inline std::shared_ptr<Expression> makeFittingWord32(std::shared_ptr<Expression> value, SourceLocation loc);

inline std::shared_ptr<Expression> makeARC4Encode(
	std::shared_ptr<Expression> value, WType const* wtype, SourceLocation loc)
{
	// A biguint word (typed or Yul) fits 32 bytes: its zero-extended word is
	// the arc4 uint256/int256 encoding, without puya's runtime length check.
	if (value && value->wtype == WType::biguintType())
		if (auto const* uintN = dynamic_cast<ARC4UIntN const*>(wtype); uintN && uintN->n() == 256)
		{
			auto word = makeFittingWord32(std::move(value), loc);
			return makeReinterpretCast(std::move(word), wtype, std::move(loc));
		}
	// A narrower biguint known to fit its N/8 bytes (masked, decoded) is zero-extended the same way.
	if (value && value->wtype == WType::biguintType())
		if (auto const* uintN = dynamic_cast<ARC4UIntN const*>(wtype); uintN && uintN->n() % 8 == 0)
			if (auto const width = maxByteWidth(*value); width && *width <= uintN->n() / 8)
			{
				std::shared_ptr<Expression> bytes = makeAsBytes(std::move(value), loc);
				if (staticByteWidth(*bytes) != uintN->n() / 8) bytes = makeZeroExtendToN(std::move(bytes), uintN->n() / 8, loc);
				return makeReinterpretCast(std::move(bytes), wtype, std::move(loc));
			}
	if (value && value->wtype == WType::uint64Type())
		if (auto const* uintN = dynamic_cast<ARC4UIntN const*>(wtype))
		{
			if (uintN->isSigned())
			{
				// Signed sub-word: extract low n/8 bytes of itob(value).
				// `b&` mask does NOT shrink byte width (AVM keeps the wider
				// operand's length), so the len<=n/8 check would wrongly revert.
				int const n = uintN->n();
				std::shared_ptr<Expression> bytes = makeItob(std::move(value), loc);
				if (n < 64 && n % 8 == 0) bytes = makeExtract(std::move(bytes), 8 - n / 8, n / 8, loc);
				value = makeAsBiguint(std::move(bytes), loc);
			}
		}

	// biguint → arc4.uintN (N<256): `b&` masks leave leading zero bytes (AVM keeps
	// wider operand width), breaking puya's `len<=n/8` check. Trim to low n/8
	// bytes; exactly n/8 bytes are the encoding itself (no runtime length check).
	if (value && value->wtype == WType::biguintType())
		if (auto const* uintN = dynamic_cast<ARC4UIntN const*>(wtype))
		{
			int const n = uintN->n();
			if (n < 256 && n % 8 == 0)
			{
				auto low = makeLowBytes(std::move(value), n / 8, loc);
				if (staticByteWidth(*low) == n / 8) return makeReinterpretCast(std::move(low), wtype, std::move(loc));
				value = makeAsBiguint(std::move(low), loc);
			}
		}

	auto node = makeNode<ARC4Encode>(std::move(loc), wtype);
	node->value = std::move(value);
	return node;
}

// Narrow biguint to uint64 (low 8 bytes).
inline std::shared_ptr<IntrinsicCall> makeBiguintToUInt64(
	std::shared_ptr<Expression> value, SourceLocation loc)
{
	auto bytes = makeAsBytes(value, loc);
	if (auto const width = maxByteWidth(*bytes); width && *width <= 8) return makeBtoi(std::move(bytes), loc); // btoi takes 0..8 bytes
	// A known width takes its low 8 bytes directly (a full storage word, a hash).
	if (auto const width = staticByteWidth(*bytes); width && *width > 8)
		return makeBtoi(makeExtract(std::move(bytes), *width - 8, 8, loc), loc);
	// Unknown width: the remainder mod 2^64 has at most 8 bytes.
	if (value->wtype == WType::biguintType())
		return makeBtoi(makeAsBytes(makeBigUIntBinOp(std::move(value), BigUIntBinaryOperator::Mod,
			makeIntegerConstant("18446744073709551616", loc, WType::biguintType()), loc), loc), loc);
	return makeBtoi(makeLeftPadToN(std::move(bytes), 8, loc), loc);
}

// Widen uint64 to biguint: asBiguint(itob(value)).
inline std::shared_ptr<ReinterpretCast> makeUInt64ToBiguint(std::shared_ptr<Expression> value, SourceLocation const& loc)
{
	return makeAsBiguint(makeItob(std::move(value), loc), loc);
}

/// A word known to fit 32 bytes: a Solidity value of at most 256 bits (int,
/// enum, UDVT, address, bool, bytesN) or a Yul word (every Yul value is
/// reduced mod 2^256, `x.slot` included). Not a storage slot handle, which
/// can exceed 2^256. Zero-extending suffices; no trim.
inline std::shared_ptr<Expression> makeFittingWord32(std::shared_ptr<Expression> value, SourceLocation loc)
{
	auto bytes = makeAsBytes(std::move(value), loc);
	if (staticByteWidth(*bytes)) return makeLeftPadToN(std::move(bytes), 32, loc); // exact pad, width stays known
	auto word = makeZeroExtendToN(std::move(bytes), 32, loc);
	word->resultWidth = 32; // the operand is at most 32 bytes
	return word;
}

// Fixed 32-byte ABI word → uint64: btoi(extract(word, 24, 8)).
// Use makeBiguintToUInt64 for variable-width inputs.
inline std::shared_ptr<IntrinsicCall> makeWord32ToUInt64(
	std::shared_ptr<Expression> word32, SourceLocation loc)
{
	auto last8 = makeExtract(std::move(word32), 24, 8, loc);
	return makeBtoi(std::move(last8), std::move(loc));
}

/// The high `n` bytes of a 32-byte word are zero: `bitlen(word) <= 8 * (32 - n)`.
inline std::shared_ptr<Expression> makeWordHighZero(std::shared_ptr<Expression> word, int n, SourceLocation loc)
{
	return makeNumericCompare(makeIntrinsicCall("bitlen", WType::uint64Type(), loc, {}, {std::move(word)}),
		NumericComparison::Lte, makeIntegerConstant(static_cast<uint64_t>(8 * (32 - n)), loc), loc);
}

/// A 32-byte word's high 24 bytes are zero: it fits a uint64.
inline std::shared_ptr<Expression> makeWordFitsUInt64(std::shared_ptr<Expression> word, SourceLocation loc)
{
	return makeWordHighZero(std::move(word), 24, loc);
}

/// A placeholder for a value not known at compile time — substituted
/// before deployment. Compiles to `pushbytes TMPL_<name>` in TEAL.
struct TemplateVar: Expression
{
	std::string nodeType() const override { return "TemplateVar"; }
	std::string name;
};

inline std::shared_ptr<TemplateVar> makeTemplateVar(
	std::string name, WType const* wtype, SourceLocation loc)
{
	auto node = makeNode<TemplateVar>(std::move(loc), wtype);
	node->name = std::move(name);
	return node;
}

/// Another compilation-set contract's compiled program, resolved by the
/// backend once it has compiled that contract: ((approval page 0, page 1),
/// (clear page 0, page 1), extra program pages, global uints, global bytes,
/// local uints, local bytes).
struct CompiledContract: Expression
{
	std::string nodeType() const override { return "CompiledContract"; }
	std::string contract; ///< the Contract root's id
};

inline std::shared_ptr<CompiledContract> makeCompiledContract(
	std::string contract, WType const* wtype, SourceLocation loc)
{
	auto node = makeNode<CompiledContract>(std::move(loc), wtype);
	node->contract = std::move(contract);
	return node;
}

struct Copy: Expression
{
	std::string nodeType() const override { return "Copy"; }
	std::shared_ptr<Expression> value;
};

inline std::shared_ptr<Copy> makeCopy(std::shared_ptr<Expression> value, SourceLocation loc)
{
	auto node = makeNode<Copy>(std::move(loc), value->wtype);
	node->value = std::move(value);
	return node;
}

struct SingleEvaluation: Expression
{
	std::string nodeType() const override { return "SingleEvaluation"; }
	std::shared_ptr<Expression> source;
	int id = 0;
	/// A statement emitted before every use asserts the value below this bound (builder-side fact; not
	/// serialized).
	std::optional<uint64_t> below;
};

/// The value of an integer constant that fits a uint64, else nullopt.
inline std::optional<uint64_t> uint64Literal(Expression const* _e)
{
	auto const* literal = dynamic_cast<IntegerConstant const*>(_e);
	if (!literal || literal->value.empty() || literal->value.size() > 20
		|| literal->value.find_first_not_of("0123456789") != std::string::npos)
		return std::nullopt;
	unsigned __int128 value = 0;
	for (char digit: literal->value)
		value = value * 10 + static_cast<unsigned>(digit - '0');
	if (value > std::numeric_limits<uint64_t>::max()) return std::nullopt;
	return static_cast<uint64_t>(value);
}

inline std::optional<int> staticByteWidth(Expression const& value)
{
	if (auto const* bytes = dynamic_cast<BytesWType const*>(value.wtype); bytes && bytes->length())
		return *bytes->length();
	if (value.wtype == WType::accountType()) return 32;
	if (auto const* bytes = dynamic_cast<BytesConstant const*>(&value))
		return static_cast<int>(bytes->value.size());
	if (auto const* cast = dynamic_cast<ReinterpretCast const*>(&value))
		return cast->expr ? staticByteWidth(*cast->expr) : std::nullopt;
	if (auto const* single = dynamic_cast<SingleEvaluation const*>(&value))
		return single->source ? staticByteWidth(*single->source) : std::nullopt;
	if (auto const* sub = dynamic_cast<SubroutineCallExpression const*>(&value))
		return sub->resultWidth;
	// An ARC-4 uint256 decoded to a biguint is its 32 wire bytes.
	if (auto const* decode = dynamic_cast<ARC4Decode const*>(&value); decode && value.wtype == WType::biguintType())
		if (auto const* n = dynamic_cast<ARC4UIntN const*>(decode->value->wtype); n && n->n() == 256) return 32;
	auto const* call = dynamic_cast<IntrinsicCall const*>(&value);
	if (!call) return std::nullopt;
	if (call->resultWidth) return call->resultWidth;
	auto literalCount = [](Expression const* e) -> std::optional<int> {
		auto const count = uint64Literal(e);
		return count && *count < 1000000 ? std::optional<int>(static_cast<int>(*count)) : std::nullopt;
	};
	if (call->opCode == "itob") return 8;
	if (call->opCode == "sha256" || call->opCode == "keccak256" || call->opCode == "sha512_256"
		|| call->opCode == "sha3_256") return 32;
	if (call->opCode == "extract" && call->immediates.size() == 2)
		if (auto const* n = std::get_if<int>(&call->immediates[1]); n && *n > 0) return *n;
	if (call->opCode == "bzero" && call->stackArgs.size() == 1) return literalCount(call->stackArgs[0].get());
	if (call->opCode == "extract3" && call->stackArgs.size() == 3) return literalCount(call->stackArgs[2].get());
	if (call->opCode == "concat" && call->stackArgs.size() == 2)
		if (auto a = staticByteWidth(*call->stackArgs[0]), b = staticByteWidth(*call->stackArgs[1]); a && b)
			return *a + *b;
	if (call->opCode == "substring" && call->immediates.size() == 2)
		if (auto const* s = std::get_if<int>(&call->immediates[0]), *e = std::get_if<int>(&call->immediates[1]); s && e && *e > *s)
			return *e - *s;
	if (call->opCode == "box_extract" && call->stackArgs.size() == 3) return literalCount(call->stackArgs[2].get());
	// These keep their first operand's width.
	if ((call->opCode == "replace2" || call->opCode == "replace3" || call->opCode == "setbyte" || call->opCode == "setbit"
			|| call->opCode == "b~") && !call->stackArgs.empty())
		return staticByteWidth(*call->stackArgs[0]);
	// `bzero(n) b| x` (makeZeroExtendToN) is n bytes when x is at most n.
	if (call->opCode == "b|" && call->stackArgs.size() == 2)
		if (auto const* zero = dynamic_cast<IntrinsicCall const*>(call->stackArgs[0].get());
			zero && zero->opCode == "bzero" && zero->stackArgs.size() == 1)
			if (auto const n = literalCount(zero->stackArgs[0].get()))
				if (auto const x = maxByteWidth(*call->stackArgs[1]); x && *x <= *n)
					return *n;
	// Bitwise byte operations zero-extend both operands to the wider one.
	if ((call->opCode == "b|" || call->opCode == "b&" || call->opCode == "b^") && call->stackArgs.size() == 2)
		if (auto a = staticByteWidth(*call->stackArgs[0]), b = staticByteWidth(*call->stackArgs[1]); a && b)
			return std::max(*a, *b);
	return std::nullopt;
}

/// An upper bound on the byte width of `value`: its static width, a biguint
/// constant's width, a byte-math remainder by a constant (results carry no
/// leading zeros), or a bitwise combination (the wider operand's width).
inline std::optional<int> maxByteWidth(Expression const& value)
{
	if (auto const width = staticByteWidth(value)) return width;
	if (auto const* cast = dynamic_cast<ReinterpretCast const*>(&value))
		return cast->expr ? maxByteWidth(*cast->expr) : std::nullopt;
	if (auto const* single = dynamic_cast<SingleEvaluation const*>(&value))
		return single->source ? maxByteWidth(*single->source) : std::nullopt;
	// An ARC-4 uintN decoded to a biguint carries at most N/8 bytes.
	if (auto const* decode = dynamic_cast<ARC4Decode const*>(&value); decode && value.wtype == WType::biguintType())
		if (auto const* n = dynamic_cast<ARC4UIntN const*>(decode->value->wtype)) return (n->n() + 7) / 8;
	// Byte width of a decimal biguint constant, less `_minus` (0 or 1).
	auto constantWidth = [](Expression const* e, int _minus) -> std::optional<int> {
		auto const* c = dynamic_cast<IntegerConstant const*>(e);
		if (!c || c->wtype != WType::biguintType() || c->value.empty() || c->value.size() > 160
			|| c->value.find_first_not_of("0123456789") != std::string::npos) return std::nullopt;
		std::string digits = c->value;
		for (size_t i = digits.size(); _minus && i-- > 0;) // decimal decrement
		{
			if (digits[i] != '0') { --digits[i]; break; }
			digits[i] = '9';
		}
		int width = 0;
		while (digits.find_first_not_of('0') != std::string::npos) // divide by 256 until zero
		{
			std::string quotient;
			unsigned remainder = 0;
			for (char d: digits)
			{
				remainder = remainder * 10 + static_cast<unsigned>(d - '0');
				if (!quotient.empty() || remainder >= 256) quotient += static_cast<char>('0' + remainder / 256);
				remainder %= 256;
			}
			digits = quotient.empty() ? "0" : quotient;
			++width;
		}
		return width;
	};
	if (auto const width = constantWidth(&value, 0)) return width;
	if (auto const* conditional = dynamic_cast<ConditionalExpression const*>(&value);
		conditional && conditional->trueExpr && conditional->falseExpr)
		if (auto a = maxByteWidth(*conditional->trueExpr), b = maxByteWidth(*conditional->falseExpr); a && b)
			return std::max(*a, *b);
	auto const* op = dynamic_cast<BigUIntBinaryOperation const*>(&value);
	if (!op || !op->left || !op->right) return std::nullopt;
	// The remainder is below the modulus (a zero modulus fails the program).
	if (op->op == BigUIntBinaryOperator::Mod) return constantWidth(op->right.get(), 1);
	if (op->op == BigUIntBinaryOperator::BitAnd || op->op == BigUIntBinaryOperator::BitOr
		|| op->op == BigUIntBinaryOperator::BitXor)
		if (auto a = maxByteWidth(*op->left), b = maxByteWidth(*op->right); a && b)
			return std::max(*a, *b);
	return std::nullopt;
}

/// The biguint value is below 2^(8n): maxByteWidth, plus the arithmetic
/// results (minimal big-endian, so their width bounds the value).
inline std::optional<int> maxValueBytes(Expression const& value)
{
	if (auto const width = maxByteWidth(value)) return width;
	auto const* op = dynamic_cast<BigUIntBinaryOperation const*>(&value);
	if (!op || !op->left || !op->right) return std::nullopt;
	auto const a = maxValueBytes(*op->left);
	if (!a) return std::nullopt;
	if (op->op == BigUIntBinaryOperator::Sub || op->op == BigUIntBinaryOperator::FloorDiv) return a;
	auto const b = maxValueBytes(*op->right);
	if (!b) return std::nullopt;
	if (op->op == BigUIntBinaryOperator::Add) return std::max(*a, *b) + 1;
	if (op->op == BigUIntBinaryOperator::Mult) return *a + *b;
	return std::nullopt;
}

inline std::optional<int> maxUInt64Bits(Expression const& value)
{
	if (value.wtype == WType::boolType()) return 1;
	if (value.wtype != WType::uint64Type()) return std::nullopt;
	auto bitLength = [](uint64_t v) { int n = 0; for (; v; v >>= 1) ++n; return n; };
	auto bits = [](std::shared_ptr<Expression> const& e) { return e ? maxUInt64Bits(*e) : std::nullopt; };
	if (auto const c = uint64Literal(&value)) return bitLength(*c);
	if (auto const* var = dynamic_cast<VarExpression const*>(&value)) return var->maxBits;
	if (auto const* cast = dynamic_cast<ReinterpretCast const*>(&value)) return bits(cast->expr);
	if (auto const* single = dynamic_cast<SingleEvaluation const*>(&value)) return bits(single->source);
	if (auto const* decode = dynamic_cast<ARC4Decode const*>(&value))
		if (auto const* n = dynamic_cast<ARC4UIntN const*>(decode->value->wtype); n && n->n() <= 64) return n->n();
	if (auto const* call = dynamic_cast<IntrinsicCall const*>(&value))
	{
		if (call->opCode == "getbyte") return 8;
		if (call->opCode == "getbit") return 1;
		if (call->opCode == "extract_uint16") return 16;
		if (call->opCode == "extract_uint32") return 32;
		if (call->opCode == "btoi" && call->stackArgs.size() == 1)
			if (auto const width = maxByteWidth(*call->stackArgs[0]); width && *width <= 8) return *width * 8;
	}
	if (auto const* conditional = dynamic_cast<ConditionalExpression const*>(&value))
	{
		auto const t = bits(conditional->trueExpr), f = bits(conditional->falseExpr);
		if (t && f) return std::max(*t, *f);
	}
	if (auto const* op = dynamic_cast<UInt64BinaryOperation const*>(&value))
	{
		auto const l = bits(op->left), r = bits(op->right);
		switch (op->op)
		{
		case UInt64BinaryOperator::BitAnd:
			if (l && r) return std::min(*l, *r);
			return l ? l : r;
		case UInt64BinaryOperator::BitOr:
		case UInt64BinaryOperator::BitXor:
			if (l && r) return std::max(*l, *r);
			break;
		case UInt64BinaryOperator::RShift:
			if (auto const s = uint64Literal(op->right.get()); s && *s < 64) return std::max(0, l.value_or(64) - int(*s));
			break;
		case UInt64BinaryOperator::Mod:
			if (auto const m = uint64Literal(op->right.get()); m && *m > 0) return bitLength(*m - 1);
			break;
		default: break;
		}
	}
	return std::nullopt;
}

/// `value & (2^bits - 1)`, or `value` when it is already below 2^bits (a uint64 is, from 64 bits on).
inline std::shared_ptr<Expression> makeMaskToBits(std::shared_ptr<Expression> value, int bits, SourceLocation loc)
{
	if (bits <= 0) throw std::logic_error("makeMaskToBits: " + std::to_string(bits) + " bits");
	if (bits >= 64) return value;
	if (auto const known = maxUInt64Bits(*value); known && *known <= bits) return value;
	return makeUInt64BinOp(std::move(value), UInt64BinaryOperator::BitAnd,
		makeIntegerConstant((uint64_t{1} << bits) - 1, loc), loc);
}

inline std::shared_ptr<SingleEvaluation> makeSingleEvaluation(
	std::shared_ptr<Expression> source, WType const* wtype, int id, SourceLocation loc)
{
	auto node = makeNode<SingleEvaluation>(std::move(loc), wtype);
	node->source = std::move(source);
	node->id = id;
	return node;
}

// Globally unique id for SingleEvaluation. puya's cache is keyed by (source, _id)
// per function — two independent nodes wrapping equal sources with equal ids would
// wrongly merge. Share an evaluation by referencing the same node, not reusing an id.
inline int nextSingleEvalId()
{
	return (1 << 20) + NameGen::next("SingleEvaluation") + 1;
}


// OperandPlan's MATERIALIZE-ONCE primitive: given an
// expression referenced MORE THAN ONCE, ensure it evaluates exactly once.
// A trivially-duplicable LEAF (var / constant / already-SingleEvaluation) is
// returned as-is — duplicating it is unobservable and cheaper than a temp;
// everything else is wrapped in SingleEvaluation. Prefer this over a raw
// makeSingleEvaluation for the "reference N times" intent: it centralizes the
// skip-trivial-leaf decision and skips a pointless SE on a constant/var operand.
// (Licenses DUPLICATION only — it never makes evaluation conditional; scope a
// CONDITIONAL operand with ContractContext::lowerOperand instead. And it
// is NOT for IDENTITY-FORCING: a site that wraps to stop two attrs-equal exprs
// from merging (itxn call caching) needs an unconditional raw
// makeSingleEvaluation — the skip-leaf shortcut would defeat it.)
inline std::shared_ptr<Expression> makeEvalOnce(
	std::shared_ptr<Expression> expr, SourceLocation loc)
{
	if (!expr
		|| dynamic_cast<SingleEvaluation const*>(expr.get())
		|| dynamic_cast<VarExpression const*>(expr.get())
		|| isConstantExpression(expr.get()))
		return expr;
	auto const* wt = expr->wtype;
	return makeSingleEvaluation(std::move(expr), wt, nextSingleEvalId(), std::move(loc));
}

/// `[uint16 len][bytes]` viewed as the dynamic ARC4 byte array `arc4Type`.
inline std::shared_ptr<Expression> makeArc4DynamicBytes(
	std::shared_ptr<Expression> rawBytes, WType const* arc4Type, SourceLocation loc)
{
	auto bytes = makeEvalOnce(std::move(rawBytes), loc);
	auto encoded = makeConcat(makeUInt16Bytes(makeLen(bytes, loc), loc), bytes, loc);
	return makeReinterpretCast(std::move(encoded), arc4Type, std::move(loc));
}

struct CheckedMaybe: Expression
{
	std::string nodeType() const override { return "CheckedMaybe"; }
	std::shared_ptr<Expression> expr;
	std::string comment;
	/// The check is that the value is below this bound (builder-side fact; not serialized).
	std::optional<uint64_t> below;
};

/// `expr` is a (value, ok) tuple: its value, asserting ok with `comment`.
inline std::shared_ptr<CheckedMaybe> makeCheckedMaybe(
	std::shared_ptr<Expression> expr, WType const* wtype, std::string comment, SourceLocation loc)
{
	auto node = makeNode<CheckedMaybe>(std::move(loc), wtype);
	node->expr = std::move(expr);
	node->comment = std::move(comment);
	return node;
}

struct Emit: Expression
{
	std::string nodeType() const override { return "Emit"; }
	std::shared_ptr<Expression> value;
};

inline std::shared_ptr<Emit> makeEmit(
	std::shared_ptr<Expression> value, SourceLocation loc)
{
	auto node = makeNode<Emit>(std::move(loc), WType::voidType());
	node->value = std::move(value);
	return node;
}

struct NewArray: Expression
{
	std::string nodeType() const override { return "NewArray"; }
	std::vector<std::shared_ptr<Expression>> values;
};

// Empty NewArray with location and wtype set; caller fills values.
inline std::shared_ptr<NewArray> makeNewArray(
	WType const* wtype, SourceLocation loc)
{
	return makeNode<NewArray>(std::move(loc), wtype);
}

struct ArrayLength: Expression
{
	std::string nodeType() const override { return "ArrayLength"; }
	std::shared_ptr<Expression> array;
};

inline std::shared_ptr<ArrayLength> makeArrayLength(
	std::shared_ptr<Expression> array, WType const* wtype, SourceLocation loc)
{
	auto node = makeNode<ArrayLength>(std::move(loc), wtype);
	node->array = std::move(array);
	return node;
}

struct ArrayPop: Expression
{
	std::string nodeType() const override { return "ArrayPop"; }
	std::shared_ptr<Expression> base;
};

struct ArrayConcat: Expression
{
	std::string nodeType() const override { return "ArrayConcat"; }
	std::shared_ptr<Expression> left;
	std::shared_ptr<Expression> right;
};

struct ArrayExtend: Expression
{
	std::string nodeType() const override { return "ArrayExtend"; }
	std::shared_ptr<Expression> base;
	std::shared_ptr<Expression> other;
};

// `base.push(elem)` → wrap elem in a single-element NewArray, then ArrayExtend.
inline std::shared_ptr<ArrayExtend> makeArrayPushOne(
	std::shared_ptr<Expression> base, std::shared_ptr<Expression> elem,
	WType const* arrWType, SourceLocation loc)
{
	auto singleArr = makeNewArray(arrWType, loc);
	singleArr->values.push_back(std::move(elem));
	auto node = makeNode<ArrayExtend>(std::move(loc), WType::voidType());
	node->base = std::move(base);
	node->other = std::move(singleArr);
	return node;
}

struct ConvertArray: Expression
{
	std::string nodeType() const override { return "ConvertArray"; }
	std::shared_ptr<Expression> expr;
};

inline std::shared_ptr<ConvertArray> makeConvertArray(
	std::shared_ptr<Expression> expr, WType const* wtype, SourceLocation loc)
{
	auto node = makeNode<ConvertArray>(std::move(loc), wtype);
	node->expr = std::move(expr);
	return node;
}

/// Named child expressions in the order they were added. The serializer writes them in that order and Puya
/// evaluates them in it, so a builder's insertion order is the evaluation order.
class NamedExpressions
{
public:
	using Entry = std::pair<std::string, std::shared_ptr<Expression>>;

	/// The child named `_name`, appended empty when absent.
	std::shared_ptr<Expression>& operator[](std::string const& _name)
	{
		auto it = find(_name);
		return it != m_entries.end() ? it->second : m_entries.emplace_back(_name, nullptr).second;
	}
	/// Appends `_name` unless present; false when it was.
	bool emplace(std::string _name, std::shared_ptr<Expression> _value)
	{
		if (find(_name) != m_entries.end()) return false;
		m_entries.emplace_back(std::move(_name), std::move(_value));
		return true;
	}
	auto begin() { return m_entries.begin(); }
	auto end() { return m_entries.end(); }
	auto begin() const { return m_entries.begin(); }
	auto end() const { return m_entries.end(); }
	size_t size() const { return m_entries.size(); }
	bool empty() const { return m_entries.empty(); }

private:
	std::vector<Entry>::iterator find(std::string const& _name)
	{
		return std::find_if(m_entries.begin(), m_entries.end(), [&](Entry const& _e) { return _e.first == _name; });
	}
	std::vector<Entry> m_entries;
};

struct NewStruct: Expression
{
	std::string nodeType() const override { return "NewStruct"; }
	NamedExpressions values;
};

// Empty NewStruct with location and wtype set; the caller fills `values`.
inline std::shared_ptr<NewStruct> makeNewStruct(
	WType const* wtype, SourceLocation loc)
{
	return makeNode<NewStruct>(std::move(loc), wtype);
}

// Rebuild an ARC4Struct with one field replaced (copy-on-write; struct is immutable bytes).
inline std::shared_ptr<NewStruct> makeStructWithReplacedField(
	ARC4Struct const* structType,
	std::shared_ptr<Expression> const& readBase,
	std::string const& fieldName,
	std::shared_ptr<Expression> newValue,
	SourceLocation const& loc)
{
	auto newStruct = makeNewStruct(structType, loc);
	for (auto const& [fname, ftype]: structType->fields())
	{
		if (fname == fieldName)
			newStruct->values[fname] = std::move(newValue);
		else
			newStruct->values[fname] = makeFieldExpression(readBase, fname, ftype, loc);
	}
	return newStruct;
}

struct NamedTupleExpression: Expression
{
	std::string nodeType() const override { return "NamedTupleExpression"; }
	NamedExpressions values;
};

struct StateGet: Expression
{
	std::string nodeType() const override { return "StateGet"; }
	std::shared_ptr<Expression> field;
	std::shared_ptr<Expression> defaultValue;
};

// State field read with a default for uninitialized slots.
inline std::shared_ptr<StateGet> makeStateGet(
	std::shared_ptr<Expression> field,
	std::shared_ptr<Expression> defaultValue,
	WType const* wtype, SourceLocation loc)
{
	auto node = makeNode<StateGet>(std::move(loc), wtype);
	node->field = std::move(field);
	node->defaultValue = std::move(defaultValue);
	return node;
}

struct StateExists: Expression
{
	std::string nodeType() const override { return "StateExists"; }
	std::shared_ptr<Expression> field;
};

struct StateDelete: Expression
{
	std::string nodeType() const override { return "StateDelete"; }
	std::shared_ptr<Expression> field;
};

// Rebuild an IndexExpression/FieldExpression chain as a writable target:
// strip ARC4Decode wrappers (puya rejects them as lvalues). A StateGet reads
// an immutable, which solc keeps to value types: never the base of a chain.
// Returns a fresh chain; input shared_ptrs are not mutated.
inline std::shared_ptr<Expression> makeWritableTarget(
	std::shared_ptr<Expression> e)
{
	if (auto const* ie = dynamic_cast<IndexExpression const*>(e.get()))
	{
		auto newBase = makeWritableTarget(ie->base);
		if (newBase.get() == ie->base.get())
			return e;
		auto ne = makeNode<IndexExpression>(ie->sourceLocation, ie->wtype);
		ne->base = std::move(newBase);
		ne->index = ie->index;
		return ne;
	}
	if (auto const* fe = dynamic_cast<FieldExpression const*>(e.get()))
	{
		auto newBase = makeWritableTarget(fe->base);
		if (newBase.get() == fe->base.get())
			return e;
		auto ne = makeNode<FieldExpression>(fe->sourceLocation, fe->wtype);
		ne->base = std::move(newBase);
		ne->name = fe->name;
		return ne;
	}
	if (auto const* dec = dynamic_cast<ARC4Decode const*>(e.get()))
		return makeWritableTarget(dec->value);
	return e;
}

struct StateGetEx: Expression
{
	std::string nodeType() const override { return "StateGetEx"; }
	std::shared_ptr<Expression> field;
};

// Storage expressions
struct AppStateExpression: Expression
{
	std::string nodeType() const override { return "AppStateExpression"; }
	std::shared_ptr<Expression> key;
	std::optional<std::string> existsAssertionMessage;
};

inline std::shared_ptr<AppStateExpression> makeAppStateExpression(
	std::shared_ptr<Expression> key, WType const* wtype, SourceLocation loc)
{
	auto node = makeNode<AppStateExpression>(std::move(loc), wtype);
	node->key = std::move(key);
	return node;
}

struct AppAccountStateExpression: Expression
{
	std::string nodeType() const override { return "AppAccountStateExpression"; }
	std::shared_ptr<Expression> key;
	std::shared_ptr<Expression> account;
	std::optional<std::string> existsAssertionMessage;
};

struct BoxValueExpression: Expression
{
	std::string nodeType() const override { return "BoxValueExpression"; }
	std::shared_ptr<Expression> key;
	std::optional<std::string> existsAssertionMessage;
};

// Inner transactions
struct CreateInnerTransaction: Expression
{
	std::string nodeType() const override { return "CreateInnerTransaction"; }
	NamedExpressions fields;
};

// Fields of a txn of `type` with TypeEnum set and a zero (pooled) Fee.
inline std::shared_ptr<CreateInnerTransaction> makeInnerTxnFields(int type, SourceLocation loc)
{
	auto node = makeNode<CreateInnerTransaction>(loc, WType::innerTransactionFieldsType(type));
	node->fields["TypeEnum"] = makeIntegerConstant(std::to_string(type), loc);
	node->fields["Fee"] = makeZero(loc);
	return node;
}

struct SubmitInnerTransaction: Expression
{
	std::string nodeType() const override { return "SubmitInnerTransaction"; }
	std::vector<std::shared_ptr<Expression>> itxns;
};

/// The type Puya gives `submit(itxns...)` (WType::submittedType); nullptr when there is no transaction or one
/// is not typed inner-transaction fields.
inline WType const* submittedTypeOf(std::vector<std::shared_ptr<Expression>> const& itxns)
{
	std::vector<int> types;
	for (auto const& itxn: itxns)
	{
		auto const* fields = itxn ? dynamic_cast<WInnerTransactionFields const*>(itxn->wtype) : nullptr;
		if (!fields || !fields->transactionType()) return nullptr;
		types.push_back(*fields->transactionType());
	}
	return types.empty() ? nullptr : WType::submittedType(types);
}

/// `submit(itxns...)`. Puya derives the node's type from its transactions, so it is derived here, not stated.
inline std::shared_ptr<SubmitInnerTransaction> makeSubmitInnerTransaction(
	std::vector<std::shared_ptr<Expression>> itxns, SourceLocation loc)
{
	auto const* wtype = submittedTypeOf(itxns);
	if (!wtype) throw std::logic_error("submit of an expression that is not typed inner-transaction fields");
	auto node = makeNode<SubmitInnerTransaction>(std::move(loc), wtype);
	node->itxns = std::move(itxns);
	return node;
}

struct InnerTransactionField: Expression
{
	std::string nodeType() const override { return "InnerTransactionField"; }
	std::shared_ptr<Expression> itxn;
	std::string field;
	std::shared_ptr<Expression> arrayIndex;
};

struct CommaExpression: Expression
{
	std::string nodeType() const override { return "CommaExpression"; }
	std::vector<std::shared_ptr<Expression>> expressions;
};

// CommaExpression of `expressions` (evaluated in order; the last is the value).
inline std::shared_ptr<CommaExpression> makeCommaExpression(
	WType const* wtype, SourceLocation loc, std::initializer_list<std::shared_ptr<Expression>> expressions = {})
{
	auto node = makeNode<CommaExpression>(std::move(loc), wtype);
	node->expressions = expressions;
	return node;
}

struct MethodConstant: Expression
{
	std::string nodeType() const override { return "MethodConstant"; }
	std::string value;
};

inline std::shared_ptr<MethodConstant> makeMethodConstant(
	std::string value, WType const* wtype, SourceLocation loc)
{
	auto node = makeNode<MethodConstant>(std::move(loc), wtype);
	node->value = std::move(value);
	return node;
}

struct AddressConstant: Expression
{
	std::string nodeType() const override { return "AddressConstant"; }
	std::string value;
};

struct PuyaLibCall: Expression
{
	std::string nodeType() const override { return "PuyaLibCall"; }
	std::string func; // enum name, e.g. "ensure_budget"
	std::vector<CallArg> args;
};

// ─── Statements ─────────────────────────────────────────────────────────────

struct Statement
{
	virtual ~Statement() = default;
	virtual std::string nodeType() const = 0;
	SourceLocation sourceLocation;
};

struct Block: Statement
{
	std::string nodeType() const override { return "Block"; }
	std::vector<std::shared_ptr<Statement>> body;
	std::optional<std::string> label;
	std::optional<std::string> comment;
};

// Empty Block at `loc`. Caller appends to `body`.
inline std::shared_ptr<Block> makeBlock(SourceLocation loc)
{
	return makeNode<Block>(std::move(loc));
}
inline std::shared_ptr<Block> makeBlock(SourceLocation loc, std::vector<std::shared_ptr<Statement>> body)
{
	auto block = makeBlock(std::move(loc));
	block->body = std::move(body);
	return block;
}

// Move every element of `items` onto the end of `out`.
template<class T, class Items>
void appendAll(std::vector<T>& out, Items&& items)
{
	for (auto& item: items) out.push_back(std::move(item));
}

// Move every element of `items`, in order, before the first element of `out`.
template<class T, class Items>
void prependAll(std::vector<T>& out, Items&& items)
{
	out.insert(out.begin(), std::make_move_iterator(items.begin()), std::make_move_iterator(items.end()));
}

struct ExpressionStatement: Statement
{
	std::string nodeType() const override { return "ExpressionStatement"; }
	std::shared_ptr<Expression> expr;
};

// Construct an ExpressionStatement.
inline std::shared_ptr<ExpressionStatement> makeExpressionStatement(
	std::shared_ptr<Expression> expr,
	SourceLocation loc)
{
	auto node = makeNode<ExpressionStatement>(std::move(loc));
	node->expr = std::move(expr);
	return node;
}

// `submit(itxns...)` as a statement.
inline std::shared_ptr<ExpressionStatement> makeSubmitStatement(
	std::vector<std::shared_ptr<Expression>> itxns, SourceLocation loc)
{
	auto submit = makeSubmitInnerTransaction(std::move(itxns), loc);
	return makeExpressionStatement(std::move(submit), std::move(loc));
}

// Raw `itxn_field <name>` / argument-less op statements, for an inner
// transaction begun and submitted by hand (structured ones cannot cross subroutines).
inline void pushItxnField(std::vector<std::shared_ptr<Statement>>& out, std::string name,
	std::shared_ptr<Expression> value, SourceLocation const& loc)
{
	out.push_back(makeExpressionStatement(makeIntrinsicCall("itxn_field", WType::voidType(), loc,
		{std::move(name)}, {std::move(value)}), loc));
}
inline void pushRawOp(std::vector<std::shared_ptr<Statement>>& out, std::string op, SourceLocation const& loc)
{
	out.push_back(makeExpressionStatement(makeIntrinsicCall(std::move(op), WType::voidType(), loc), loc));
}

/// `n` bytes of sign fill for a two's-complement value whose sign byte is
/// `bytes[signIndex]`: 0xff… when negative, else zeros. Branch-free
/// (`select` on the sign bit); a constant folds.
inline std::shared_ptr<Expression> makeSignFill(
	std::shared_ptr<Expression> bytes, uint64_t signIndex, uint64_t n, SourceLocation loc)
{
	auto ones = std::vector<uint8_t>(static_cast<size_t>(n), 0xff);
	Expression const* source = bytes.get();
	while (auto const* once = dynamic_cast<SingleEvaluation const*>(source)) source = once->source.get();
	if (auto const* constant = dynamic_cast<BytesConstant const*>(source); constant && signIndex < constant->value.size())
		return constant->value[signIndex] & 0x80 ? std::shared_ptr<Expression>(makeBytesConstant(std::move(ones), loc))
			: makeBzero(static_cast<int>(n), loc);
	auto negative = makeIntrinsicCall("getbit", WType::uint64Type(), loc,
		{std::move(bytes), std::shared_ptr<Expression>(makeIntegerConstant(signIndex * 8, loc))});
	return makeIntrinsicCall("select", WType::bytesType(), loc, {std::shared_ptr<Expression>(makeBzero(static_cast<int>(n), loc)),
		std::shared_ptr<Expression>(makeBytesConstant(std::move(ones), loc)), std::shared_ptr<Expression>(std::move(negative))});
}

/// `ensure_budget(budget, fee_source)`: raise the opcode budget with OpUp
/// inner calls, paid from `feeSource` (0 = group credit, 1 = app account).
inline std::shared_ptr<ExpressionStatement> makeEnsureBudgetStatement(
	std::shared_ptr<Expression> budget, std::shared_ptr<Expression> feeSource, SourceLocation loc)
{
	auto call = makeNode<PuyaLibCall>(loc, WType::voidType());
	call->func = "ensure_budget";
	call->args = {CallArg{std::string("required_budget"), std::move(budget)},
		CallArg{std::string("fee_source"), std::move(feeSource)}};
	return makeExpressionStatement(std::move(call), std::move(loc));
}

/// `log value` as a statement.
inline std::shared_ptr<ExpressionStatement> makeLogStatement(std::shared_ptr<Expression> value, SourceLocation loc)
{
	auto log = makeIntrinsicCall("log", WType::voidType(), loc);
	log->stackArgs.push_back(std::move(value));
	return makeExpressionStatement(std::move(log), std::move(loc));
}

/// The ARC-4 return log: `log(0x151f7c75 ++ payload)`.
inline std::shared_ptr<ExpressionStatement> makeArc4ReturnLog(std::shared_ptr<Expression> payload, SourceLocation loc)
{
	auto prefix = makeBytesConstant({0x15, 0x1f, 0x7c, 0x75}, loc);
	return makeLogStatement(makeConcat(std::move(prefix), std::move(payload), loc), loc);
}

/// `return 1`: halt the application call successfully.
inline std::shared_ptr<ExpressionStatement> makeReturnTrue(SourceLocation loc)
{
	auto halt = makeIntrinsicCall("return", WType::voidType(), loc);
	halt->stackArgs.push_back(makeTrue(loc));
	return makeExpressionStatement(std::move(halt), std::move(loc));
}

/// `assert(condition, message)` as a statement, both at `loc`.
inline std::shared_ptr<ExpressionStatement> makeAssertStatement(
	std::shared_ptr<Expression> condition,
	SourceLocation loc,
	std::optional<std::string> errorMessage = std::nullopt)
{
	auto assertion = makeAssert(std::move(condition), loc, std::move(errorMessage));
	return makeExpressionStatement(std::move(assertion), std::move(loc));
}

struct ReturnStatement: Statement
{
	std::string nodeType() const override { return "ReturnStatement"; }
	std::shared_ptr<Expression> value;
};

// Construct a ReturnStatement (value is nullable).
inline std::shared_ptr<ReturnStatement> makeReturnStatement(
	std::shared_ptr<Expression> value,
	SourceLocation loc)
{
	auto node = makeNode<ReturnStatement>(std::move(loc));
	node->value = std::move(value);
	return node;
}

struct IfElse: Statement
{
	std::string nodeType() const override { return "IfElse"; }
	std::shared_ptr<Expression> condition;
	std::shared_ptr<Block> ifBranch;
	std::shared_ptr<Block> elseBranch; // nullable
};

// IfElse statement; elseBranch may be null.
inline std::shared_ptr<IfElse> makeIfElse(
	std::shared_ptr<Expression> condition,
	std::shared_ptr<Block> ifBranch,
	std::shared_ptr<Block> elseBranch,
	SourceLocation loc)
{
	auto node = makeNode<IfElse>(std::move(loc));
	node->condition = std::move(condition);
	node->ifBranch = std::move(ifBranch);
	node->elseBranch = std::move(elseBranch);
	return node;
}

struct WhileLoop: Statement
{
	std::string nodeType() const override { return "WhileLoop"; }
	std::shared_ptr<Expression> condition;
	std::shared_ptr<Block> loopBody;
};

// `while (condition) loopBody`.
inline std::shared_ptr<WhileLoop> makeWhileLoop(
	std::shared_ptr<Expression> condition,
	std::shared_ptr<Block> loopBody,
	SourceLocation loc)
{
	auto node = makeNode<WhileLoop>(std::move(loc));
	node->condition = std::move(condition);
	node->loopBody = std::move(loopBody);
	return node;
}

struct LoopExit: Statement
{
	std::string nodeType() const override { return "LoopExit"; }
};

// `break;` statement.
inline std::shared_ptr<LoopExit> makeLoopExit(SourceLocation loc)
{
	return makeNode<LoopExit>(std::move(loc));
}

struct LoopContinue: Statement
{
	std::string nodeType() const override { return "LoopContinue"; }
};

// `continue;` statement.
inline std::shared_ptr<LoopContinue> makeLoopContinue(SourceLocation loc)
{
	return makeNode<LoopContinue>(std::move(loc));
}

struct AssignmentStatement: Statement
{
	std::string nodeType() const override { return "AssignmentStatement"; }
	std::shared_ptr<Expression> target;
	std::shared_ptr<Expression> value;
};

// Construct an AssignmentStatement.
inline std::shared_ptr<AssignmentStatement> makeAssignmentStatement(
	std::shared_ptr<Expression> target,
	std::shared_ptr<Expression> value,
	SourceLocation loc)
{
	auto node = makeNode<AssignmentStatement>(std::move(loc));
	node->target = std::move(target);
	node->value = std::move(value);
	checkAssignableTarget(node->target.get(), node->sourceLocation);
	return node;
}

// Append `index = index + 1` to `body`; returns `while (index < bound) body`.
inline std::shared_ptr<WhileLoop> makeCountedWhile(std::shared_ptr<Expression> const& index,
	std::shared_ptr<Expression> bound, std::shared_ptr<Block> body, SourceLocation const& loc)
{
	body->body.push_back(makeAssignmentStatement(index,
		makeUInt64BinOp(index, UInt64BinaryOperator::Add, makeOne(loc), loc), loc));
	return makeWhileLoop(makeNumericCompare(index, NumericComparison::Lt, std::move(bound), loc), std::move(body), loc);
}

// Assign `value` to a fresh generated local `NameGen::local(prefix, key)` in `out`; returns a read of it.
inline std::shared_ptr<VarExpression> makePinned(std::vector<std::shared_ptr<Statement>>& out,
	std::string prefix, std::string const& key, std::shared_ptr<Expression> value, SourceLocation const& loc)
{
	auto local = Local::fresh(prefix, key, value->wtype).at(loc);
	out.push_back(makeAssignmentStatement(local, std::move(value), loc));
	return local;
}

/// makePinned unless `value` is already a local or a constant, which can be
/// referenced again as is.
inline std::shared_ptr<Expression> makePinnedUnlessTrivial(std::vector<std::shared_ptr<Statement>>& out,
	std::string prefix, std::string const& key, std::shared_ptr<Expression> value, SourceLocation const& loc)
{
	if (dynamic_cast<VarExpression const*>(value.get()) || isConstantExpression(value.get()))
		return value;
	return makePinned(out, std::move(prefix), key, std::move(value), loc);
}

/// The components of a tuple value, without evaluating it twice or changing shared nodes. With a
/// statement sink the whole tuple is pinned first, before component conversions emit any effects;
/// without one, a tuple literal gives its items and anything else shares one evaluation.
inline std::vector<std::shared_ptr<Expression>> tupleItems(
	std::shared_ptr<Expression> value, SourceLocation const& loc,
	std::vector<std::shared_ptr<Statement>>* prepend = nullptr)
{
	auto const* type = dynamic_cast<WTuple const*>(value->wtype);
	if (!type) throw std::logic_error("tupleItems: the value is not a tuple");
	if (!prepend)
		if (auto const* literal = dynamic_cast<TupleExpression const*>(value.get()))
			return literal->items;
	if (prepend) value = makePinned(*prepend, "__tuple_", "TupleValue", std::move(value), loc);
	else value = makeEvalOnce(std::move(value), loc);
	std::vector<std::shared_ptr<Expression>> items;
	for (size_t i = 0; i < type->types().size(); ++i)
		items.push_back(makeTupleItem(value, static_cast<int>(i), type->types()[i], loc));
	return items;
}

struct Goto: Statement
{
	std::string nodeType() const override { return "Goto"; }
	std::string target;
};

struct Switch: Statement
{
	std::string nodeType() const override { return "Switch"; }
	std::shared_ptr<Expression> value;
	std::vector<std::pair<std::shared_ptr<Expression>, std::shared_ptr<Block>>> cases;
	std::shared_ptr<Block> defaultCase;
};

struct ForInLoop: Statement
{
	std::string nodeType() const override { return "ForInLoop"; }
	std::shared_ptr<Expression> sequence;
	std::shared_ptr<Expression> items;
	std::shared_ptr<Block> loopBody;
};

struct UInt64AugmentedAssignment: Statement
{
	std::string nodeType() const override { return "UInt64AugmentedAssignment"; }
	std::shared_ptr<Expression> target;
	UInt64BinaryOperator op;
	std::shared_ptr<Expression> value;
};

struct BigUIntAugmentedAssignment: Statement
{
	std::string nodeType() const override { return "BigUIntAugmentedAssignment"; }
	std::shared_ptr<Expression> target;
	BigUIntBinaryOperator op;
	std::shared_ptr<Expression> value;
};

// ─── Contract member nodes ──────────────────────────────────────────────────

struct SubroutineArgument
{
	SubroutineArgument() = default;
	SubroutineArgument(
		std::string _name, WType const* _wtype, SourceLocation _sourceLocation)
		: name(std::move(_name)), sourceLocation(std::move(_sourceLocation)),
		  wtype(_wtype)
	{
	}

	std::string name;
	SourceLocation sourceLocation;
	WType const* wtype = WType::voidType();
};

struct ContractMethod
{
	ContractMethod() = default;
	ContractMethod(
		std::string _cref, std::string _memberName,
		WType const* _returnType, std::vector<SubroutineArgument> _args,
		SourceLocation _sourceLocation)
		: sourceLocation(_sourceLocation), args(std::move(_args)),
		  returnType(_returnType), body(makeBlock(_sourceLocation)),
		  cref(std::move(_cref)), memberName(std::move(_memberName))
	{
	}

	SourceLocation sourceLocation;
	std::vector<SubroutineArgument> args;
	WType const* returnType = WType::voidType();
	std::shared_ptr<Block> body;
	MethodDocumentation documentation;
	std::optional<bool> inlineOpt;
	bool pure = false;
	std::string cref; // contract reference (fully qualified name)
	std::string memberName;
	std::optional<ARC4MethodConfig> arc4MethodConfig;
};

struct AppStorageDefinition
{
	SourceLocation sourceLocation;
	std::string memberName;
	AppStorageKind storageKind = AppStorageKind::AppGlobal;
	WType const* storageWType = WType::bytesType();
	std::shared_ptr<Expression> key;
	bool isMap = false; // true for mapping types (key_wtype != null in AWST JSON)
	WType const* keyWType = nullptr; // map key type (null → box key bytes)
	std::optional<std::string> description;
};

/// An app-global state slot named `_name`; its key is the name's UTF-8 bytes
/// unless `_key` is given.
inline AppStorageDefinition makeAppGlobalDefinition(std::string const& _name, WType const* _type,
	SourceLocation const& _loc, std::shared_ptr<Expression> _key = nullptr)
{
	AppStorageDefinition definition;
	definition.memberName = _name;
	definition.sourceLocation = _loc;
	definition.storageKind = AppStorageKind::AppGlobal;
	definition.storageWType = _type;
	definition.key = _key ? std::move(_key) : makeUtf8BytesConstant(_name, _loc);
	return definition;
}

struct StateTotals
{
	std::optional<int> globalUints;
	std::optional<int> localUints;
	std::optional<int> globalBytes;
	std::optional<int> localBytes;
};

// ─── Root nodes ─────────────────────────────────────────────────────────────

struct RootNode
{
	virtual ~RootNode() = default;
	virtual std::string nodeType() const = 0;
	SourceLocation sourceLocation;
	/// Keeps raw WType links valid after builder reset/destruction. Not serialized.
	std::shared_ptr<WTypeArena const> typeArena;
};

struct Contract: RootNode
{
	std::string nodeType() const override { return "Contract"; }
	std::string id;
	std::string name;
	std::optional<std::string> description;
	std::vector<std::string> methodResolutionOrder;
	ContractMethod approvalProgram;
	ContractMethod clearProgram;
	std::vector<ContractMethod> methods;
	std::vector<AppStorageDefinition> appState;
	std::optional<StateTotals> stateTotals;
	std::vector<int> reservedScratchSpace;
	std::optional<int> avmVersion;
};

struct Subroutine: RootNode
{
	std::string nodeType() const override { return "Subroutine"; }
	std::string id;
	std::string name;
	std::vector<SubroutineArgument> args;
	WType const* returnType = WType::voidType();
	std::shared_ptr<Block> body;
	MethodDocumentation documentation;
	std::optional<bool> inlineOpt;
	bool pure = false;
};

inline std::shared_ptr<Subroutine> makeSubroutine(
	std::string id, std::string name, std::vector<SubroutineArgument> args,
	WType const* returnType, std::shared_ptr<Block> body, bool pure, SourceLocation loc)
{
	auto node = makeNode<Subroutine>(std::move(loc));
	node->id = std::move(id);
	node->name = std::move(name);
	node->args = std::move(args);
	node->returnType = returnType;
	node->body = std::move(body);
	node->pure = pure;
	return node;
}

// Stateless lsig (mirrors puya's LogicSignature). Emitted for contracts `is LogicSig`
// (AVM.sol). Entry function body becomes `program`; no application-only opcodes or fields
// (state, boxes, logs, inner txns, ...).
struct LogicSignature: RootNode
{
	std::string nodeType() const override { return "LogicSignature"; }
	std::string id;
	std::string shortName;
	std::shared_ptr<Subroutine> program;
	std::optional<std::string> docstring;
	std::vector<int> reservedScratchSpace;
	std::optional<int> avmVersion;
	std::optional<bool> validateEncoding;
};

// ─── Node lists ─────────────────────────────────────────────────────────────

// Every concrete Expression / Statement node, in serializer dispatch order.
// Visit.cpp and AWSTSerializer.cpp expand these for their dynamic_cast
// ladders, so a node added here without a per-node arm in each fails to
// build instead of silently falling through. No node derives from another
// node, so the order only has to be stable, not topological.
#define PUYASOL_AWST_EXPRESSION_NODES(X) \
	X(IntegerConstant) \
	X(BoolConstant) \
	X(BytesConstant) \
	X(StringConstant) \
	X(VoidConstant) \
	X(VarExpression) \
	X(UInt64BinaryOperation) \
	X(BigUIntBinaryOperation) \
	X(BytesBinaryOperation) \
	X(BytesUnaryOperation) \
	X(NumericComparisonExpression) \
	X(BytesComparisonExpression) \
	X(BooleanBinaryOperation) \
	X(Not) \
	X(AssertExpression) \
	X(AssignmentExpression) \
	X(ConditionalExpression) \
	X(SubroutineCallExpression) \
	X(IntrinsicCall) \
	X(FieldExpression) \
	X(IndexExpression) \
	X(TupleExpression) \
	X(TupleItemExpression) \
	X(ARC4Encode) \
	X(ARC4Decode) \
	X(ARC4FromBytes) \
	X(ARC4Router) \
	X(ReinterpretCast) \
	X(TemplateVar) \
	X(CompiledContract) \
	X(Copy) \
	X(SingleEvaluation) \
	X(CheckedMaybe) \
	X(Emit) \
	X(AppStateExpression) \
	X(AppAccountStateExpression) \
	X(BoxValueExpression) \
	X(StateGet) \
	X(StateExists) \
	X(StateDelete) \
	X(StateGetEx) \
	X(NewArray) \
	X(ArrayLength) \
	X(ArrayPop) \
	X(ArrayConcat) \
	X(ArrayExtend) \
	X(ConvertArray) \
	X(NewStruct) \
	X(NamedTupleExpression) \
	X(CreateInnerTransaction) \
	X(SubmitInnerTransaction) \
	X(InnerTransactionField) \
	X(CommaExpression) \
	X(MethodConstant) \
	X(AddressConstant) \
	X(PuyaLibCall)

#define PUYASOL_AWST_STATEMENT_NODES(X) \
	X(Block) \
	X(ExpressionStatement) \
	X(ReturnStatement) \
	X(IfElse) \
	X(WhileLoop) \
	X(LoopExit) \
	X(LoopContinue) \
	X(AssignmentStatement) \
	X(Goto) \
	X(Switch) \
	X(ForInLoop) \
	X(UInt64AugmentedAssignment) \
	X(BigUIntAugmentedAssignment)

#define PUYASOL_AWST_CHECK_NODE(Base, Node) static_assert(std::is_base_of_v<Base, Node>);
#define PUYASOL_AWST_CHECK_EXPRESSION_NODE(Node) PUYASOL_AWST_CHECK_NODE(Expression, Node)
#define PUYASOL_AWST_CHECK_STATEMENT_NODE(Node) PUYASOL_AWST_CHECK_NODE(Statement, Node)
PUYASOL_AWST_EXPRESSION_NODES(PUYASOL_AWST_CHECK_EXPRESSION_NODE)
PUYASOL_AWST_STATEMENT_NODES(PUYASOL_AWST_CHECK_STATEMENT_NODE)
#undef PUYASOL_AWST_CHECK_STATEMENT_NODE
#undef PUYASOL_AWST_CHECK_EXPRESSION_NODE
#undef PUYASOL_AWST_CHECK_NODE

// Defined here — after every constant node type is complete (declaration
// beside checkAssignableTarget, which the assignment factories call).
inline bool isConstantExpression(Expression const* _e)
{
	// A tuple of constants (a declared storage handle) is one too.
	if (auto const* tuple = dynamic_cast<TupleExpression const*>(_e))
		return !tuple->items.empty() && std::all_of(tuple->items.begin(), tuple->items.end(),
			[](auto const& _item) { return isConstantExpression(_item.get()); });
	return dynamic_cast<IntegerConstant const*>(_e)
		|| dynamic_cast<BoolConstant const*>(_e)
		|| dynamic_cast<BytesConstant const*>(_e)
		|| dynamic_cast<StringConstant const*>(_e)
		|| dynamic_cast<VoidConstant const*>(_e)
		|| dynamic_cast<MethodConstant const*>(_e)
		|| dynamic_cast<AddressConstant const*>(_e);
}

inline bool isAssignableExpression(Expression const* _e)
{
	return dynamic_cast<VarExpression const*>(_e) || dynamic_cast<FieldExpression const*>(_e)
		|| dynamic_cast<IndexExpression const*>(_e) || dynamic_cast<TupleExpression const*>(_e)
		|| dynamic_cast<AppStateExpression const*>(_e) || dynamic_cast<AppAccountStateExpression const*>(_e)
		|| dynamic_cast<BoxValueExpression const*>(_e);
}

} // namespace puyasol::awst
