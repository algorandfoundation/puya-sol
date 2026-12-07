#include "builder/storage/StorageMapper.h"
#include "builder/avm/ExecutionContext.h"
#include "builder/solc/SourceAnalysis.h"
#include "builder/solc/SourceLocConvert.h"
#include "builder/solc/StateVarWalker.h"
#include "builder/types/TypeCoercion.h"

#include "AvmLimits.h"
#include "Logger.h"

#include <libsolidity/ast/AST.h>
#include <liblangutil/SourceLocation.h>

#include <set>

namespace puyasol::builder
{

void StorageMapper::beginContract(solidity::frontend::ContractDefinition const& _contract, std::string const& _sourceFile)
{
	m_immutableKeys.clear();
	std::set<std::string> usedNames;
	forEachStateVar(_contract, [&](auto const* var)
	{
		// Immutables keep named cells. Declaration identity,
		// not a base contract's spelling, determines which physical cell is used.
		if (!var->immutable() || m_immutableKeys.count(var->id()))
			return;
		std::string keyName = var->name();
		if (usedNames.count(keyName))
		{
			std::string owner;
			if (auto const* oc = dynamic_cast<solidity::frontend::ContractDefinition const*>(var->scope()))
				owner = oc->name();
			keyName += "." + (owner.empty() ? "dup" : owner);
			if (usedNames.count(keyName))
				keyName += "." + std::to_string(var->id());
			Logger::instance().debug(
				"state variable '" + var->name() + "' is declared by more than "
				"one base contract; storing the " + owner + " one as '"
				+ keyName + "'", m_typeMapper.sourceMap().toAwstLoc(_sourceFile, var->location()));
		}
		usedNames.insert(keyName);
		m_immutableKeys.emplace(var->id(), ExecutionContext::globalKey(std::move(keyName)));
	});
}

std::vector<awst::AppStorageDefinition> StorageMapper::mapStateVariables(
	solidity::frontend::ContractDefinition const& _contract,
	std::string const& _sourceFile)
{
	std::vector<awst::AppStorageDefinition> defs;
	std::set<int64_t> seen;
	forEachStateVar(_contract, [&](auto const* var)
	{
		auto const key = m_immutableKeys.find(var->id());
		if (key == m_immutableKeys.end() || !seen.insert(var->id()).second)
			return;
		auto const loc = m_typeMapper.sourceMap().toAwstLoc(_sourceFile, var->location());
		defs.push_back(awst::makeAppGlobalDefinition(key->second, m_typeMapper.map(var->type()), loc,
			awst::makeUtf8BytesConstant(key->second, loc, awst::WType::stateKeyType())));
	});
	return defs;
}

std::string StorageMapper::immutableKey(solidity::frontend::VariableDeclaration const& _var) const
{
	if (auto it = m_immutableKeys.find(_var.id()); it != m_immutableKeys.end())
		return it->second;
	// Foreign declarations can be visited speculatively. Never reuse a key
	// from another contract, and do not cache it in this contract's namespace.
	// Only an immutable's name is shortened to a key.
	return _var.immutable() ? ExecutionContext::globalKey(_var.name()) : _var.name();
}

std::shared_ptr<awst::Expression> StorageMapper::createStateRead(
	std::string const& _varName,
	awst::WType const* _type,
	awst::SourceLocation const& _loc,
	bool _fromCodeApp
)
{
	if (_fromCodeApp && m_typeMapper.program().runsAsCopy())
	{
		bool const flag = _type == awst::WType::boolType();
		auto const* stored = flag ? awst::WType::uint64Type() : _type;
		auto* tupleType = m_typeMapper.createType<awst::WTuple>(
			std::vector<awst::WType const*>{stored, awst::WType::boolType()});
		auto read = awst::makeEvalOnce(awst::makeIntrinsicCall("app_global_get_ex", tupleType, _loc, {},
			{ExecutionContext::codeAppId(m_typeMapper.program(), _loc),
				awst::makeUtf8BytesConstant(_varName, _loc, awst::WType::stateKeyType())}), _loc);
		std::shared_ptr<awst::Expression> value = awst::makeTupleItem(read, 0, stored, _loc);
		if (flag)
			return awst::makeNumericCompare(std::move(value), awst::NumericComparison::Ne, awst::makeZero(_loc), _loc);
		return awst::makeConditional(awst::makeTupleItem(read, 1, awst::WType::boolType(), _loc),
			std::move(value), TypeCoercion::makeDefaultValue(_type, _loc), _type, _loc);
	}
	auto target = awst::makeAppStateExpression(awst::makeUtf8BytesConstant(_varName, _loc, awst::WType::stateKeyType()), _type, _loc);

	// An absent global reads as the type's Solidity default, as an unwritten box does.
	return awst::makeStateGet(std::move(target), TypeCoercion::makeDefaultValue(_type, _loc), _type, _loc);
}

} // namespace puyasol::builder
