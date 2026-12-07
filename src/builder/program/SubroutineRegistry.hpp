#pragma once

/// @file SubroutineRegistry.hpp
/// Whole-unit checks for AWST roots: identity and reference invariants, the
/// subroutines the programs reach, and removal of root subroutines nothing calls.
/// Header-only (one consumer).

#include "awst/Node.h"
#include "awst/StatementWalk.h"
#include "awst/Visit.h"
#include "Logger.h"

#include <algorithm>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace puyasol::builder
{

namespace subroutine_registry_detail
{
/// Puya keeps one of two same-named arguments silently.
inline void uniqueArguments(std::vector<awst::SubroutineArgument> const& _args, std::string const& _callable)
{
	std::set<std::string> names;
	for (auto const& arg: _args)
		if (!names.insert(arg.name).second)
			Logger::instance().error("'" + _callable + "' declares argument '" + arg.name + "' twice",
				arg.sourceLocation);
}

/// A user declaration that reuses a generated member or state name would share
/// it (Puya keeps one method body; a key would alias), so both must be unique.
inline void uniqueContractNames(awst::Contract const& _contract)
{
	auto reject = [&](std::string const& _message, awst::SourceLocation const& _loc) {
		Logger::instance().error(_message + " in contract '" + _contract.name
			+ "'; the name may be reserved for generated code, rename it", _loc);
	};
	std::map<std::pair<std::string, std::string>, awst::SourceLocation const*> members;
	for (auto const* method: {&_contract.approvalProgram, &_contract.clearProgram})
		members.emplace(std::pair{method->cref, method->memberName}, &method->sourceLocation);
	for (auto const& method: _contract.methods)
	{
		auto const [first, fresh] = members.emplace(std::pair{method.cref, method.memberName}, &method.sourceLocation);
		// at the user's declaration: a generated member carries the contract's line, which comes first
		if (!fresh)
			reject("member '" + method.memberName + "' is defined twice",
				first->second->line > method.sourceLocation.line ? *first->second : method.sourceLocation);
		uniqueArguments(method.args, method.memberName);
	}
	std::set<std::string> stateNames;
	std::set<std::pair<awst::AppStorageKind, std::vector<uint8_t>>> stateKeys;
	for (auto const& state: _contract.appState)
	{
		if (!stateNames.insert(state.memberName).second)
			reject("state '" + state.memberName + "' is defined twice", state.sourceLocation);
		auto const* key = dynamic_cast<awst::BytesConstant const*>(state.key.get());
		if (!key)
			continue;
		if (!stateKeys.emplace(state.storageKind, key->value).second)
			reject("state key of '" + state.memberName + "' is used twice", state.sourceLocation);
	}
}
} // namespace subroutine_registry_detail

/// Ids the contract bodies (and logic signatures, `_includeLsig`) call, transitively. A subroutine without a
/// body is reached but not walked.
inline std::set<std::string> reachableSubroutines(std::vector<std::shared_ptr<awst::RootNode>> const& _roots,
	bool _includeLsig)
{
	std::map<std::string, awst::Subroutine const*> definitions;
	for (auto const& root: _roots)
		if (auto const* sub = dynamic_cast<awst::Subroutine const*>(root.get())) definitions.emplace(sub->id, sub);
	std::set<std::string> reached;
	std::vector<awst::Block const*> pending;
	auto const reach = [&](awst::Block const& _body) {
		awst::visitExpressions(_body, [&](awst::Expression const& _expression) {
			auto const* id = awst::subroutineIdOf(_expression);
			if (!id) return;
			if (!reached.insert(id->target).second) return;
			if (auto const def = definitions.find(id->target); def != definitions.end() && def->second->body)
				pending.push_back(def->second->body.get());
		});
	};
	awst::forEachRootBody(_roots,
		[&](awst::Block& _body, auto const&, awst::Subroutine* _sub) { if (!_sub) reach(_body); },
		/*_includeClear=*/true, _includeLsig);
	while (!pending.empty())
	{
		auto const* body = pending.back();
		pending.pop_back();
		reach(*body);
	}
	return reached;
}

/// Remove the root subroutines no contract, logic signature or reachable
/// subroutine calls: helpers are emitted per shape and codec whether or not a
/// program uses them, and Puya would only discard them after lowering each to
/// IR. Returns the number removed.
inline size_t removeUnreferencedRootSubroutines(std::vector<std::shared_ptr<awst::RootNode>>& _roots)
{
	auto const reachable = reachableSubroutines(_roots, /*_includeLsig=*/true);
	size_t const before = _roots.size();
	std::erase_if(_roots, [&](std::shared_ptr<awst::RootNode> const& root) {
		auto const* subroutine = dynamic_cast<awst::Subroutine const*>(root.get());
		return subroutine && !reachable.count(subroutine->id);
	});
	return before - _roots.size();
}

/// Reject duplicate root identities, unresolved root subroutine calls, and
/// duplicate member, argument or state names (errors are logged).
inline void validateAwstRoots(
	std::vector<std::shared_ptr<awst::RootNode>> const& _roots)
{
	using subroutine_registry_detail::uniqueArguments;
	using subroutine_registry_detail::uniqueContractNames;
	std::set<std::string> definitions;
	std::map<std::string, awst::SourceLocation> references;
	std::set<std::string> rootIds;
	auto define = [&](auto const& node) {
		if (node.id.empty() || !rootIds.insert(node.id).second)
			Logger::instance().error("empty or duplicate AWST root id '" + node.id + "'",
				node.sourceLocation);
	};

	for (auto const& root: _roots)
	{
		if (auto const* subroutine = dynamic_cast<awst::Subroutine const*>(root.get()))
		{
			define(*subroutine);
			definitions.insert(subroutine->id);
			uniqueArguments(subroutine->args, subroutine->name);
			continue;
		}
		if (auto const* contract = dynamic_cast<awst::Contract const*>(root.get()))
		{
			define(*contract);
			uniqueContractNames(*contract);
			continue;
		}
		if (auto const* logicSig = dynamic_cast<awst::LogicSignature const*>(root.get()))
			define(*logicSig);
	}
	awst::forEachRootBody(_roots, [&](awst::Block const& _body, auto const&, awst::Subroutine*) {
		awst::visitExpressions(_body, [&](awst::Expression const& _expression) {
			if (auto const* id = awst::subroutineIdOf(_expression))
				references.try_emplace(id->target, _expression.sourceLocation);
		});
	});

	for (auto const& [id, location]: references)
		if (!definitions.count(id))
			Logger::instance().error("unresolved root subroutine id '" + id + "'", location);
}

} // namespace puyasol::builder
