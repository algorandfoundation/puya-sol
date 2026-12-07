#include "awst/AWSTSerializer.h"

#include <algorithm>
#include <iterator>
#include <string_view>
#include <limits>
#include <stdexcept>
#include <boost/multiprecision/cpp_int.hpp>

namespace puyasol::awst
{

using njson = nlohmann::ordered_json;

namespace
{

// AWST enum spellings, indexed by the (zero-based, contiguous) enum value.
constexpr char const* kBytesEncodings[] = {"unknown", "base16", "base32", "base64", "utf8"};
constexpr char const* kUInt64BinOps[] = {"+", "-", "*", "//", "%", "**", "<<", ">>", "|", "^", "&"};
constexpr char const* kBigUIntBinOps[] = {"+", "-", "*", "//", "%", "|", "^", "&"};
constexpr char const* kNumericComps[] = {"==", "!=", "<", "<=", ">", ">="};
constexpr char const* kEqualityComps[] = {"==", "!="};
constexpr char const* kBoolBinOps[] = {"and", "or"};
constexpr char const* kBytesBinOps[] = {"+", "|", "^", "&"};
static_assert(std::size(kBytesEncodings) == size_t(awst::BytesEncoding::Utf8) + 1);
static_assert(std::size(kUInt64BinOps) == size_t(awst::UInt64BinaryOperator::BitAnd) + 1);
static_assert(std::size(kBigUIntBinOps) == size_t(awst::BigUIntBinaryOperator::BitAnd) + 1);
static_assert(std::size(kNumericComps) == size_t(awst::NumericComparison::Gte) + 1);
static_assert(std::size(kEqualityComps) == size_t(awst::EqualityComparison::Ne) + 1);
static_assert(std::size(kBoolBinOps) == size_t(awst::BinaryBooleanOperator::Or) + 1);
static_assert(std::size(kBytesBinOps) == size_t(awst::BytesBinaryOperator::BitAnd) + 1);

/// RFC1924 base85: a short final group is zero-padded, then cut to its length + 1.
std::string base85Encode(std::vector<uint8_t> const& _data)
{
	static constexpr char alphabet[] =
		"0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz!#$%&()*+-;<=>?@^_`{|}~";
	std::string result;
	for (size_t i = 0; i < _data.size(); i += 4)
	{
		uint32_t acc = 0;
		for (size_t j = i; j < i + 4; ++j) acc = (acc << 8) | (j < _data.size() ? _data[j] : 0);
		char chunk[5];
		for (int j = 4; j >= 0; --j, acc /= 85) chunk[j] = alphabet[acc % 85];
		result.append(chunk, std::min<size_t>(5, _data.size() - i + 1));
	}
	return result;
}

template<class Enum, size_t N>
char const* spelling(char const* const (&_names)[N], Enum _value)
{
	auto const index = static_cast<size_t>(_value);
	if (index >= N) throw std::logic_error("AWST serializer: enum value " + std::to_string(index) + " has no spelling");
	return _names[index];
}

/// `file:line` of a node, for an internal error.
std::string where(awst::SourceLocation const& _loc)
{
	return (_loc.file.empty() ? std::string("<no file>") : _loc.file) + ":" + std::to_string(_loc.line);
}

/// A child `_node` must have. One the builder left unset is an internal error that names the node and its
/// location; the optional children (an assert's condition, a return's value, an else branch, ...) are tested
/// at their own sites.
template<class Parent, class Child>
Child const& required(Parent const& _node, std::shared_ptr<Child> const& _child)
{
	if (!_child)
		throw std::logic_error("AWST serializer: " + _node.nodeType() + " at " + where(_node.sourceLocation)
			+ " has an unset child");
	return *_child;
}

/// A location names its source by solc's source unit name (`src/Token.sol`). Puya takes a file only as a rooted
/// path: it refuses a relative one, and a source that is no file of the machine it compiles on is a rooted name
/// to it. The name is written under `/`; one that is rooted already (a file outside the base path and the
/// include paths) as it is.
std::string rootedSourceName(std::string const& _unit)
{
	return _unit.starts_with('/') ? _unit : "/" + _unit;
}

njson serializeSourceLocation(awst::SourceLocation const& _loc)
{
	njson j;
	j["file"] = _loc.file.empty() ? njson(nullptr) : njson(rootedSourceName(_loc.file));
	j["line"] = std::max(_loc.line, 1);
	j["end_line"] = std::max(_loc.endLine, 1);
	j["comment_lines"] = _loc.commentLines;
	j["column"] = _loc.column;
	j["end_column"] = _loc.endColumn;
	return j;
}

} // namespace

njson serializeWType(awst::WType const* _type)
{
	if (!_type)
		return njson(nullptr);

	njson j;
	j["_type"] = _type->jsonType();
	j["name"] = _type->name();
	j["immutable"] = _type->immutable();

	auto serializeTypes = [](auto const& _types) {
		njson types = njson::array();
		for (auto const* t: _types) types.push_back(serializeWType(t));
		return types;
	};
	switch (_type->kind())
	{
	case awst::WTypeKind::Bytes:
	{
		auto const* bt = static_cast<awst::BytesWType const*>(_type);
		j["length"] = bt->length();
		break;
	}
	case awst::WTypeKind::ARC4UIntN:
	{
		auto const* at = static_cast<awst::ARC4UIntN const*>(_type);
		j["n"] = at->n();
		j["arc4_alias"] = at->arc4Alias().empty() ? njson(nullptr) : njson(at->arc4Alias());
		j["source_location"] = nullptr;
		break;
	}
	case awst::WTypeKind::ARC4UFixedNxM:
	{
		auto const* at = static_cast<awst::ARC4UFixedNxM const*>(_type);
		j["n"] = at->n();
		j["m"] = at->m();
		j["arc4_alias"] = nullptr;
		j["source_location"] = nullptr;
		break;
	}
	case awst::WTypeKind::ARC4Tuple:
	{
		j["types"] = serializeTypes(static_cast<awst::ARC4Tuple const*>(_type)->types());
		j["source_location"] = nullptr;
		break;
	}
	case awst::WTypeKind::ARC4DynamicArray:
	{
		auto const* at = static_cast<awst::ARC4DynamicArray const*>(_type);
		j["element_type"] = serializeWType(at->elementType());
		j["arc4_alias"] = at->arc4Alias().empty() ? njson(nullptr) : njson(at->arc4Alias());
		j["source_location"] = nullptr;
		break;
	}
	case awst::WTypeKind::ARC4StaticArray:
	{
		auto const* at = static_cast<awst::ARC4StaticArray const*>(_type);
		j["element_type"] = serializeWType(at->elementType());
		j["array_size"] = at->arraySize();
		j["arc4_alias"] = at->arc4Alias().empty() ? njson(nullptr) : njson(at->arc4Alias());
		j["source_location"] = nullptr;
		break;
	}
	case awst::WTypeKind::ARC4Struct:
	{
		auto const* at = static_cast<awst::ARC4Struct const*>(_type);
		// puya 5.x expects fields as a WTypeField array.
		njson fields = njson::array();
		for (auto const& [k, v]: at->fields())
		{
			njson field;
			field["name"] = k;
			field["wtype"] = serializeWType(v);
			field["description"] = nullptr;
			fields.push_back(std::move(field));
		}
		j["fields"] = std::move(fields);
		j["frozen"] = at->frozen();
		j["source_location"] = nullptr;
		j["desc"] = nullptr;
		break;
	}
	case awst::WTypeKind::WTuple:
	{
		auto const* at = static_cast<awst::WTuple const*>(_type);
		j["types"] = serializeTypes(at->types());
		j["names"] = at->names();
		j["source_location"] = nullptr;
		break;
	}
	case awst::WTypeKind::WInnerTransactionFields:
	case awst::WTypeKind::WInnerTransaction:
		j["transaction_type"] = static_cast<awst::WInnerTransactionBase const*>(_type)->transactionType();
		break;
	default:
		if (std::string_view{_type->jsonType()} == "ARC4Type")
			j["arc4_alias"] = nullptr;
		break;
	}

	return j;
}

namespace
{

njson serializeARC4MethodConfig(awst::ARC4MethodConfig const& _config)
{
	njson j;

	if (auto const* bare = std::get_if<awst::ARC4BareMethodConfig>(&_config))
	{
		j["_type"] = "ARC4BareMethodConfig";
		j["source_location"] = serializeSourceLocation(bare->sourceLocation);
		j["allowed_completion_types"] = njson(bare->allowedCompletionTypes);
		j["create"] = bare->create;
	}
	else if (auto const* abi = std::get_if<awst::ARC4ABIMethodConfig>(&_config))
	{
		j["_type"] = "ARC4ABIMethodConfig";
		j["source_location"] = serializeSourceLocation(abi->sourceLocation);
		j["allowed_completion_types"] = njson(abi->allowedCompletionTypes);
		j["create"] = abi->create;
		j["name"] = abi->name;
		j["readonly"] = abi->readonly;
		j["default_args"] = njson::object(); // no argument has a default
		j["resource_encoding"] = "value";
		j["validate_encoding"] = nullptr;
	}

	return j;
}

njson serializeSubroutineTarget(awst::SubroutineTarget const& _target)
{
	njson j;

	if (auto const* sub = std::get_if<awst::SubroutineID>(&_target))
	{
		j["_type"] = "SubroutineID";
		j["target"] = sub->target;
	}
	else if (auto const* inst = std::get_if<awst::InstanceMethodTarget>(&_target))
	{
		j["_type"] = "InstanceMethodTarget";
		j["member_name"] = inst->memberName;
	}
	else if (auto const* sup = std::get_if<awst::InstanceSuperMethodTarget>(&_target))
	{
		j["_type"] = "InstanceSuperMethodTarget";
		j["member_name"] = sup->memberName;
	}
	else if (auto const* ct = std::get_if<awst::ContractMethodTarget>(&_target))
	{
		j["_type"] = "ContractMethodTarget";
		j["cref"] = ct->cref;
		j["member_name"] = ct->memberName;
	}

	return j;
}

njson serializeMethodDocumentation(awst::MethodDocumentation const& _doc)
{
	njson j;
	j["description"] = _doc.description;
	j["args"] = njson(_doc.args);
	j["returns"] = _doc.returns;
	return j;
}

njson serializeSubroutineArgument(awst::SubroutineArgument const& _arg)
{
	njson j;
	j["_type"] = "SubroutineArgument";
	j["name"] = _arg.name;
	j["source_location"] = serializeSourceLocation(_arg.sourceLocation);
	j["wtype"] = serializeWType(_arg.wtype);
	return j;
}

} // namespace

njson AWSTSerializer::serialize(std::vector<std::shared_ptr<awst::RootNode>> const& _roots)
{
	Document document(*this);
	njson arr = njson::array();
	for (auto const& root: _roots)
		arr.push_back(serializeRootNode(*root));
	return arr;
}

njson AWSTSerializer::serializeRootNode(awst::RootNode const& _node)
{
	Document document(*this);
	if (auto const* contract = dynamic_cast<awst::Contract const*>(&_node))
		return serializeContract(*contract);
	if (auto const* lsig = dynamic_cast<awst::LogicSignature const*>(&_node))
		return serializeLogicSignature(*lsig);
	if (auto const* sub = dynamic_cast<awst::Subroutine const*>(&_node))
		return serializeSubroutine(*sub);
	throw std::logic_error("Unknown AWST root: " + _node.nodeType());
}

njson AWSTSerializer::serializeLogicSignature(awst::LogicSignature const& _lsig)
{
	njson j;
	j["_type"] = "LogicSignature";
	j["source_location"] = serializeSourceLocation(_lsig.sourceLocation);
	j["id"] = _lsig.id;
	j["short_name"] = _lsig.shortName;
	j["program"] = _lsig.program ? serializeSubroutine(*_lsig.program) : njson(nullptr);
	j["docstring"] = _lsig.docstring;
	j["reserved_scratch_space"] = njson(_lsig.reservedScratchSpace);
	j["avm_version"] = _lsig.avmVersion;
	j["validate_encoding"] = _lsig.validateEncoding;
	return j;
}

njson AWSTSerializer::serializeContract(awst::Contract const& _contract)
{
	njson j;
	j["_type"] = "Contract";
	j["source_location"] = serializeSourceLocation(_contract.sourceLocation);
	j["id"] = _contract.id;
	j["name"] = _contract.name;
	j["description"] = _contract.description;
	j["method_resolution_order"] = njson(_contract.methodResolutionOrder);
	j["approval_program"] = serializeContractMethod(_contract.approvalProgram);
	j["clear_program"] = serializeContractMethod(_contract.clearProgram);

	njson methods = njson::array();
	for (auto const& m: _contract.methods)
		methods.push_back(serializeContractMethod(m));
	j["methods"] = methods;

	njson appState = njson::array();
	for (auto const& s: _contract.appState)
		appState.push_back(serializeAppStorageDefinition(s));
	j["app_state"] = appState;

	j["state_totals"] = nullptr;
	if (auto const& totals = _contract.stateTotals)
		j["state_totals"] = {{"global_uints", totals->globalUints}, {"local_uints", totals->localUints},
			{"global_bytes", totals->globalBytes}, {"local_bytes", totals->localBytes}};

	j["reserved_scratch_space"] = njson(_contract.reservedScratchSpace);
	j["avm_version"] = _contract.avmVersion;

	return j;
}

template<class Callable>
void AWSTSerializer::serializeCallableFields(Callable const& callable, njson& j)
{
	j["args"] = njson::array();
	for (auto const& arg: callable.args) j["args"].push_back(serializeSubroutineArgument(arg));
	j["return_type"] = serializeWType(callable.returnType);
	j["body"] = callable.body ? serializeBlock(*callable.body) : njson(nullptr);
	j["documentation"] = serializeMethodDocumentation(callable.documentation);
	j["inline"] = callable.inlineOpt;
	j["pure"] = callable.pure;
}

njson AWSTSerializer::serializeSubroutine(awst::Subroutine const& _sub)
{
	njson j;
	j["_type"] = "Subroutine";
	j["source_location"] = serializeSourceLocation(_sub.sourceLocation);
	j["id"] = _sub.id;
	j["name"] = _sub.name;

	serializeCallableFields(_sub, j);

	return j;
}

njson AWSTSerializer::serializeContractMethod(awst::ContractMethod const& _method)
{
	njson j;
	j["_type"] = "ContractMethod";
	j["source_location"] = serializeSourceLocation(_method.sourceLocation);

	serializeCallableFields(_method, j);
	j["cref"] = _method.cref;
	j["member_name"] = _method.memberName;
	j["arc4_method_config"] = _method.arc4MethodConfig.has_value()
		? serializeARC4MethodConfig(_method.arc4MethodConfig.value())
		: njson(nullptr);

	return j;
}

njson AWSTSerializer::serializeExpression(awst::Expression const& _expr)
{
	Document document(*this);
	auto [entry, first] = m_expressions.emplace(&_expr, m_expressions.size());
	auto id = entry->second;
	if (!first) return njson{{"_$%!#REF", id}};
	njson j;
	j["_$%!#ID"] = id;
	j["_type"] = _expr.nodeType();
	j["source_location"] = serializeSourceLocation(_expr.sourceLocation);
	j["wtype"] = serializeWType(_expr.wtype);

#define PUYASOL_AWST_SERIALIZE_ARM(Node) \
	if (auto const* node = dynamic_cast<awst::Node const*>(&_expr)) \
	{ \
		serializeFields(*node, j); \
		return j; \
	}
	PUYASOL_AWST_EXPRESSION_NODES(PUYASOL_AWST_SERIALIZE_ARM)
#undef PUYASOL_AWST_SERIALIZE_ARM

	// A class left out of the node list would otherwise be written as a head without its fields.
	throw std::logic_error("AWST serializer: no arm for expression " + _expr.nodeType() + " at "
		+ where(_expr.sourceLocation));
}

void AWSTSerializer::emitStateField(awst::Expression const& _field, njson& _json)
{
	_json.erase("wtype");
	_json["field"] = serializeExpression(_field);
}

void AWSTSerializer::serializeFields(awst::IntegerConstant const& _node, njson& _json)
{
	std::string_view digits = _node.value;
	bool const negative = !digits.empty() && digits.front() == '-';
	if (!digits.empty() && (digits.front() == '-' || digits.front() == '+')) digits.remove_prefix(1);
	bool const hex = digits.starts_with("0x") || digits.starts_with("0X");
	if (hex) digits.remove_prefix(2);
	if (digits.empty() || digits.find_first_not_of(hex
		? "0123456789abcdefABCDEF" : "0123456789") != std::string_view::npos)
		throw std::invalid_argument("Invalid AWST integer: " + _node.value);
	// cpp_int autodetects octal on a leading zero. Decimal AWST strings do not.
	auto const first = digits.find_first_not_of('0');
	digits = first == std::string_view::npos ? std::string_view("0") : digits.substr(first);
	boost::multiprecision::cpp_int value((hex ? "0x" : "") + std::string(digits));
	if (negative) value = -value;
	if (value >= std::numeric_limits<int64_t>::min() && value <= std::numeric_limits<int64_t>::max())
		_json["value"] = value.convert_to<int64_t>();
	else
		_json["value"] = value.str();
	_json["teal_alias"] = nullptr;
}

void AWSTSerializer::serializeFields(awst::BoolConstant const& _node, njson& _json)
{
	_json["value"] = _node.value;
}

void AWSTSerializer::serializeFields(awst::BytesConstant const& _node, njson& _json)
{
	_json["value"] = base85Encode(_node.value);
	_json["encoding"] = spelling(kBytesEncodings, _node.encoding);
}

void AWSTSerializer::serializeFields(awst::StringConstant const& _node, njson& _json)
{
	_json["value"] = _node.value;
}

void AWSTSerializer::serializeFields(awst::VoidConstant const&, njson&)
{
	// no extra fields
}

void AWSTSerializer::serializeFields(awst::VarExpression const& _node, njson& _json)
{
	_json["name"] = _node.name;
}

void AWSTSerializer::serializeFields(awst::UInt64BinaryOperation const& _node, njson& _json)
{
	_json["left"] = serializeExpression(required(_node, _node.left));
	_json["op"] = spelling(kUInt64BinOps, _node.op);
	_json["right"] = serializeExpression(required(_node, _node.right));
}

void AWSTSerializer::serializeFields(awst::BigUIntBinaryOperation const& _node, njson& _json)
{
	_json["left"] = serializeExpression(required(_node, _node.left));
	_json["op"] = spelling(kBigUIntBinOps, _node.op);
	_json["right"] = serializeExpression(required(_node, _node.right));
}

void AWSTSerializer::serializeFields(awst::BytesBinaryOperation const& _node, njson& _json)
{
	_json["left"] = serializeExpression(required(_node, _node.left));
	_json["op"] = spelling(kBytesBinOps, _node.op);
	_json["right"] = serializeExpression(required(_node, _node.right));
}

void AWSTSerializer::serializeFields(awst::BytesUnaryOperation const& _node, njson& _json)
{
	_json["op"] = "~";
	_json["expr"] = serializeExpression(required(_node, _node.expr));
}

void AWSTSerializer::serializeFields(awst::NumericComparisonExpression const& _node, njson& _json)
{
	_json["lhs"] = serializeExpression(required(_node, _node.lhs));
	_json["operator"] = spelling(kNumericComps, _node.op);
	_json["rhs"] = serializeExpression(required(_node, _node.rhs));
}

void AWSTSerializer::serializeFields(awst::BytesComparisonExpression const& _node, njson& _json)
{
	_json["lhs"] = serializeExpression(required(_node, _node.lhs));
	_json["operator"] = spelling(kEqualityComps, _node.op);
	_json["rhs"] = serializeExpression(required(_node, _node.rhs));
}

void AWSTSerializer::serializeFields(awst::BooleanBinaryOperation const& _node, njson& _json)
{
	_json["left"] = serializeExpression(required(_node, _node.left));
	_json["op"] = spelling(kBoolBinOps, _node.op);
	_json["right"] = serializeExpression(required(_node, _node.right));
}

void AWSTSerializer::serializeFields(awst::Not const& _node, njson& _json)
{
	_json["expr"] = serializeExpression(required(_node, _node.expr));
}

void AWSTSerializer::serializeFields(awst::AssertExpression const& _node, njson& _json)
{
	_json["condition"] = _node.condition ? serializeExpression(*_node.condition) : njson(nullptr);
	_json["error_message"] = _node.errorMessage;
	_json["explicit"] = _node.isExplicit;
}

void AWSTSerializer::serializeFields(awst::AssignmentExpression const& _node, njson& _json)
{
	_json["target"] = serializeExpression(required(_node, _node.target));
	_json["value"] = serializeExpression(required(_node, _node.value));
}

void AWSTSerializer::serializeFields(awst::ConditionalExpression const& _node, njson& _json)
{
	_json["condition"] = serializeExpression(required(_node, _node.condition));
	_json["true_expr"] = serializeExpression(required(_node, _node.trueExpr));
	_json["false_expr"] = serializeExpression(required(_node, _node.falseExpr));
}

void AWSTSerializer::serializeFields(awst::SubroutineCallExpression const& _node, njson& _json)
{
	_json["target"] = serializeSubroutineTarget(_node.target);
	njson args = njson::array();
	for (auto const& arg: _node.args)
		args.push_back(serializeCallArg(_node, arg));
	_json["args"] = args;
}

void AWSTSerializer::serializeFields(awst::IntrinsicCall const& _node, njson& _json)
{
	_json["op_code"] = _node.opCode;
	njson imms = njson::array();
	for (auto const& imm: _node.immediates)
	{
		if (auto const* s = std::get_if<std::string>(&imm))
			imms.push_back(*s);
		else if (auto const* i = std::get_if<int>(&imm))
			imms.push_back(*i);
	}
	_json["immediates"] = imms;
	_json["stack_args"] = exprArray(_node, _node.stackArgs);
}

void AWSTSerializer::serializeFields(awst::FieldExpression const& _node, njson& _json)
{
	_json["base"] = serializeExpression(required(_node, _node.base));
	_json["name"] = _node.name;
}

void AWSTSerializer::serializeFields(awst::IndexExpression const& _node, njson& _json)
{
	_json["base"] = serializeExpression(required(_node, _node.base));
	_json["index"] = serializeExpression(required(_node, _node.index));
}

void AWSTSerializer::serializeFields(awst::TupleExpression const& _node, njson& _json)
{
	_json["items"] = exprArray(_node, _node.items);
}

void AWSTSerializer::serializeFields(awst::TupleItemExpression const& _node, njson& _json)
{
	_json["base"] = serializeExpression(required(_node, _node.base));
	_json["index"] = _node.index;
}

void AWSTSerializer::serializeFields(awst::ARC4Encode const& _node, njson& _json)
{
	_json["value"] = serializeExpression(required(_node, _node.value));
	_json["error_message"] = nullptr;
}

void AWSTSerializer::serializeFields(awst::ARC4Decode const& _node, njson& _json)
{
	_json["value"] = serializeExpression(required(_node, _node.value));
	_json["error_message"] = nullptr;
}

void AWSTSerializer::serializeFields(awst::ARC4FromBytes const& _node, njson& _json)
{
	_json["value"] = serializeExpression(required(_node, _node.value));
	_json["validate"] = _node.validate;
}

void AWSTSerializer::serializeFields(awst::ARC4Router const&, njson&)
{
	// no extra fields
}

void AWSTSerializer::serializeFields(awst::ReinterpretCast const& _node, njson& _json)
{
	_json["expr"] = serializeExpression(required(_node, _node.expr));
}

void AWSTSerializer::serializeFields(awst::TemplateVar const& _node, njson& _json)
{
	_json["name"] = _node.name;
}

void AWSTSerializer::serializeFields(awst::CompiledContract const& _node, njson& _json)
{
	_json["contract"] = _node.contract;
	_json["allocation_overrides"] = njson::object();
	_json["prefix"] = nullptr;
	_json["template_variables"] = njson::object();
}

void AWSTSerializer::serializeFields(awst::Copy const& _node, njson& _json)
{
	_json["value"] = serializeExpression(required(_node, _node.value));
}

void AWSTSerializer::serializeFields(awst::SingleEvaluation const& _node, njson& _json)
{
	_json["source"] = serializeExpression(required(_node, _node.source));
	// cattrs keys on `_id`, not `id`: under `id`, `_id` defaults to id(self)
	// and the single-eval cache never deduplicates.
	_json["_id"] = _node.id;
}

void AWSTSerializer::serializeFields(awst::CheckedMaybe const& _node, njson& _json)
{
	_json["expr"] = serializeExpression(required(_node, _node.expr));
	_json["comment"] = _node.comment;
}

void AWSTSerializer::serializeFields(awst::Emit const& _node, njson& _json)
{
	_json["value"] = serializeExpression(required(_node, _node.value));
}

void AWSTSerializer::serializeFields(awst::AppStateExpression const& _node, njson& _json)
{
	_json["key"] = serializeExpression(required(_node, _node.key));
	_json["exists_assertion_message"] = _node.existsAssertionMessage;
}

void AWSTSerializer::serializeFields(awst::AppAccountStateExpression const& _node, njson& _json)
{
	_json["key"] = serializeExpression(required(_node, _node.key));
	_json["account"] = serializeExpression(required(_node, _node.account));
	_json["exists_assertion_message"] = _node.existsAssertionMessage;
}

void AWSTSerializer::serializeFields(awst::BoxValueExpression const& _node, njson& _json)
{
	_json["key"] = serializeExpression(required(_node, _node.key));
	_json["exists_assertion_message"] = _node.existsAssertionMessage;
}

void AWSTSerializer::serializeFields(awst::StateGet const& _node, njson& _json)
{
	emitStateField(required(_node, _node.field), _json);
	_json["default"] = serializeExpression(required(_node, _node.defaultValue));
}

void AWSTSerializer::serializeFields(awst::StateExists const& _node, njson& _json)
{
	emitStateField(required(_node, _node.field), _json);
}

void AWSTSerializer::serializeFields(awst::StateDelete const& _node, njson& _json)
{
	_json["field"] = serializeExpression(required(_node, _node.field));
}

void AWSTSerializer::serializeFields(awst::StateGetEx const& _node, njson& _json)
{
	emitStateField(required(_node, _node.field), _json);
}

void AWSTSerializer::serializeFields(awst::NewArray const& _node, njson& _json)
{
	_json["values"] = exprArray(_node, _node.values);
}

void AWSTSerializer::serializeFields(awst::ArrayLength const& _node, njson& _json)
{
	_json["array"] = serializeExpression(required(_node, _node.array));
}

void AWSTSerializer::serializeFields(awst::ArrayPop const& _node, njson& _json)
{
	_json["base"] = serializeExpression(required(_node, _node.base));
}

void AWSTSerializer::serializeFields(awst::ArrayConcat const& _node, njson& _json)
{
	_json["left"] = serializeExpression(required(_node, _node.left));
	_json["right"] = serializeExpression(required(_node, _node.right));
}

void AWSTSerializer::serializeFields(awst::ArrayExtend const& _node, njson& _json)
{
	_json["base"] = serializeExpression(required(_node, _node.base));
	_json["other"] = serializeExpression(required(_node, _node.other));
}

void AWSTSerializer::serializeFields(awst::ConvertArray const& _node, njson& _json)
{
	_json["expr"] = serializeExpression(required(_node, _node.expr));
}

void AWSTSerializer::serializeFields(awst::NewStruct const& _node, njson& _json)
{
	njson vals = njson::object();
	for (auto const& [k, v]: _node.values)
		vals[k] = serializeExpression(required(_node, v));
	_json["values"] = vals;
}

void AWSTSerializer::serializeFields(awst::NamedTupleExpression const& _node, njson& _json)
{
	njson vals;
	for (auto const& [k, v]: _node.values)
		vals[k] = serializeExpression(required(_node, v));
	_json["values"] = vals;
}

void AWSTSerializer::serializeFields(awst::CreateInnerTransaction const& _node, njson& _json)
{
	njson fields;
	for (auto const& [k, v]: _node.fields)
		fields[k] = serializeExpression(required(_node, v));
	_json["fields"] = fields;
}

void AWSTSerializer::serializeFields(awst::SubmitInnerTransaction const& _node, njson& _json)
{
	_json["itxns"] = exprArray(_node, _node.itxns);
}

void AWSTSerializer::serializeFields(awst::InnerTransactionField const& _node, njson& _json)
{
	_json["itxn"] = serializeExpression(required(_node, _node.itxn));
	_json["field"] = _node.field;
	_json["array_index"] = _node.arrayIndex ? serializeExpression(*_node.arrayIndex) : njson(nullptr);
}

void AWSTSerializer::serializeFields(awst::CommaExpression const& _node, njson& _json)
{
	_json["expressions"] = exprArray(_node, _node.expressions);
}

void AWSTSerializer::serializeFields(awst::MethodConstant const& _node, njson& _json)
{
	njson methodSig;
	methodSig["_type"] = "MethodSignatureString";
	methodSig["source_location"] = serializeSourceLocation(_node.sourceLocation);
	methodSig["value"] = _node.value;
	_json["value"] = std::move(methodSig);
}

void AWSTSerializer::serializeFields(awst::AddressConstant const& _node, njson& _json)
{
	_json["value"] = _node.value;
}

void AWSTSerializer::serializeFields(awst::PuyaLibCall const& _node, njson& _json)
{
	_json.erase("wtype");
	_json["func"] = _node.func;
	njson args = njson::array();
	for (auto const& arg: _node.args)
		args.push_back(serializeCallArg(_node, arg));
	_json["args"] = args;
}

njson AWSTSerializer::serializeStatement(awst::Statement const& _stmt)
{
	Document document(*this);
	njson j;
	j["_type"] = _stmt.nodeType();
	j["source_location"] = serializeSourceLocation(_stmt.sourceLocation);

#define PUYASOL_AWST_SERIALIZE_ARM(Node) \
	if (auto const* node = dynamic_cast<awst::Node const*>(&_stmt)) \
	{ \
		serializeFields(*node, j); \
		return j; \
	}
	PUYASOL_AWST_STATEMENT_NODES(PUYASOL_AWST_SERIALIZE_ARM)
#undef PUYASOL_AWST_SERIALIZE_ARM

	throw std::logic_error("AWST serializer: no arm for statement " + _stmt.nodeType() + " at "
		+ where(_stmt.sourceLocation));
}

void AWSTSerializer::serializeFields(awst::Block const& _node, njson& _json)
{
	_json = serializeBlock(_node);
}

void AWSTSerializer::serializeFields(awst::ExpressionStatement const& _node, njson& _json)
{
	_json["expr"] = serializeExpression(required(_node, _node.expr));
}

void AWSTSerializer::serializeFields(awst::ReturnStatement const& _node, njson& _json)
{
	_json["value"] = _node.value ? serializeExpression(*_node.value) : njson(nullptr);
}

void AWSTSerializer::serializeFields(awst::IfElse const& _node, njson& _json)
{
	_json["condition"] = serializeExpression(required(_node, _node.condition));
	_json["if_branch"] = serializeBlock(required(_node, _node.ifBranch));
	_json["else_branch"] = _node.elseBranch ? serializeBlock(*_node.elseBranch) : njson(nullptr);
}

void AWSTSerializer::serializeFields(awst::WhileLoop const& _node, njson& _json)
{
	_json["condition"] = serializeExpression(required(_node, _node.condition));
	_json["loop_body"] = serializeBlock(required(_node, _node.loopBody));
}

void AWSTSerializer::serializeFields(awst::LoopExit const&, njson&)
{
	// no extra fields
}

void AWSTSerializer::serializeFields(awst::LoopContinue const&, njson&)
{
	// no extra fields
}

void AWSTSerializer::serializeFields(awst::AssignmentStatement const& _node, njson& _json)
{
	_json["target"] = serializeExpression(required(_node, _node.target));
	_json["value"] = serializeExpression(required(_node, _node.value));
}

void AWSTSerializer::serializeFields(awst::Goto const& _node, njson& _json)
{
	_json["target"] = _node.target;
}

void AWSTSerializer::serializeFields(awst::Switch const& _node, njson& _json)
{
	_json["value"] = serializeExpression(required(_node, _node.value));
	njson cases = njson::array();
	for (auto const& [expr, block]: _node.cases)
	{
		njson c = njson::array();
		c.push_back(serializeExpression(required(_node, expr)));
		c.push_back(serializeBlock(required(_node, block)));
		cases.push_back(c);
	}
	_json["cases"] = cases;
	_json["default_case"] = _node.defaultCase ? serializeBlock(*_node.defaultCase) : njson(nullptr);
}

void AWSTSerializer::serializeFields(awst::ForInLoop const& _node, njson& _json)
{
	_json["sequence"] = serializeExpression(required(_node, _node.sequence));
	_json["items"] = serializeExpression(required(_node, _node.items));
	_json["loop_body"] = serializeBlock(required(_node, _node.loopBody));
}

void AWSTSerializer::serializeFields(awst::UInt64AugmentedAssignment const& _node, njson& _json)
{
	_json["target"] = serializeExpression(required(_node, _node.target));
	_json["op"] = spelling(kUInt64BinOps, _node.op);
	_json["value"] = serializeExpression(required(_node, _node.value));
}

void AWSTSerializer::serializeFields(awst::BigUIntAugmentedAssignment const& _node, njson& _json)
{
	_json["target"] = serializeExpression(required(_node, _node.target));
	_json["op"] = spelling(kBigUIntBinOps, _node.op);
	_json["value"] = serializeExpression(required(_node, _node.value));
}

njson AWSTSerializer::serializeAppStorageDefinition(awst::AppStorageDefinition const& _def)
{
	njson j;
	j["_type"] = "AppStorageDefinition";
	j["source_location"] = serializeSourceLocation(_def.sourceLocation);
	j["member_name"] = _def.memberName;
	j["storage_wtype"] = serializeWType(_def.storageWType);
	j["key"] = _def.key ? serializeExpression(*_def.key) : njson(nullptr);
	j["key_wtype"] = _def.isMap
		? serializeWType(_def.keyWType ? _def.keyWType : awst::WType::boxKeyType())
		: njson(nullptr);
	j["description"] = _def.description;

	j["kind"] = static_cast<int>(_def.storageKind) + 1; // AppGlobal=1, AccountLocal=2, Box=3

	return j;
}

njson AWSTSerializer::exprArray(
	awst::Expression const& _node, std::vector<std::shared_ptr<awst::Expression>> const& _exprs)
{
	njson arr = njson::array();
	for (auto const& e: _exprs)
		arr.push_back(serializeExpression(required(_node, e)));
	return arr;
}

njson AWSTSerializer::serializeCallArg(awst::Expression const& _node, awst::CallArg const& _arg)
{
	njson j;
	j["name"] = _arg.name;
	j["value"] = serializeExpression(required(_node, _arg.value));
	return j;
}

njson AWSTSerializer::serializeBlock(awst::Block const& _block)
{
	njson j;
	j["_type"] = "Block";
	j["source_location"] = serializeSourceLocation(_block.sourceLocation);
	njson body = njson::array();
	for (auto const& stmt: _block.body)
		body.push_back(serializeStatement(required(_block, stmt)));
	j["body"] = body;
	j["label"] = _block.label;
	j["comment"] = _block.comment;
	return j;
}

} // namespace puyasol::awst
