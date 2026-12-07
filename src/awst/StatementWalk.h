#pragma once

#include "awst/Node.h"
#include "awst/Visit.h"

#include <functional>
#include <vector>

namespace puyasol::awst
{

/// Rewrite each original return and insert its evaluated prefix. Newly
/// inserted statements are not revisited by this transformation.
inline void transformReturns(
	std::vector<std::shared_ptr<Statement>>& statements,
	std::function<void(ReturnStatement&, std::vector<std::shared_ptr<Statement>>&)> const& transform)
{
	for (size_t i = 0; i < statements.size(); ++i)
		if (auto* ret = dynamic_cast<ReturnStatement*>(statements[i].get()))
		{
			std::vector<std::shared_ptr<Statement>> prefix;
			transform(*ret, prefix);
			auto const count = prefix.size();
			statements.insert(statements.begin() + static_cast<std::ptrdiff_t>(i),
				std::make_move_iterator(prefix.begin()), std::make_move_iterator(prefix.end()));
			i += count;
		}
		else
			forEachChildBlock(*statements[i], [&](Block& block, bool) {
				transformReturns(block.body, transform);
			});
}

/// Insert `make(halt location)` before every `return` opcode (a halt: Yul return/stop, selfdestruct,
/// ExecutionContext::approve), at any depth. Inserted statements are not revisited.
inline void insertBeforeHalts(std::vector<std::shared_ptr<Statement>>& statements,
	std::function<std::shared_ptr<Statement>(SourceLocation const&)> const& make)
{
	for (size_t i = 0; i < statements.size(); ++i)
	{
		auto const* statement = dynamic_cast<ExpressionStatement const*>(statements[i].get());
		auto const* halt = statement ? dynamic_cast<IntrinsicCall const*>(statement->expr.get()) : nullptr;
		if (halt && halt->opCode == "return")
			statements.insert(statements.begin() + static_cast<std::ptrdiff_t>(i++), make(halt->sourceLocation));
		else
			forEachChildBlock(*statements[i], [&](Block& block, bool) { insertBeforeHalts(block.body, make); });
	}
}

/// Every root's bodies, in root order: a subroutine's (passed as `_sub`), a contract's
/// approval, clear (`_includeClear`) and method bodies, a logic signature's program (`_includeLsig`).
inline void forEachRootBody(std::vector<std::shared_ptr<RootNode>> const& _roots,
	std::function<void(Block&, std::vector<SubroutineArgument> const&, Subroutine* _sub)> const& _fn,
	bool _includeClear = true, bool _includeLsig = true)
{
	for (auto const& root: _roots)
		if (auto* sub = dynamic_cast<Subroutine*>(root.get()))
		{
			if (sub->body) _fn(*sub->body, sub->args, sub);
		}
		else if (auto* app = dynamic_cast<Contract*>(root.get()))
		{
			if (app->approvalProgram.body) _fn(*app->approvalProgram.body, app->approvalProgram.args, nullptr);
			if (_includeClear && app->clearProgram.body) _fn(*app->clearProgram.body, app->clearProgram.args, nullptr);
			for (auto& method: app->methods)
				if (method.body) _fn(*method.body, method.args, nullptr);
		}
		else if (auto* lsig = dynamic_cast<LogicSignature*>(root.get());
			_includeLsig && lsig && lsig->program && lsig->program->body)
			_fn(*lsig->program->body, lsig->program->args, nullptr);
}

} // namespace puyasol::awst
