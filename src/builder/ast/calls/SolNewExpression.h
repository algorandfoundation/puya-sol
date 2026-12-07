#pragma once

#include "builder/ast/SolFunctionCall.h"

namespace puyasol::builder { class ConstructorWirePlan; }

namespace puyasol::builder
{

/// new bytes(N), new T[](N), new Contract(...).
/// Handles object creation expressions.
class SolNewExpression: public SolFunctionCall
{
public:
	using SolFunctionCall::SolFunctionCall;
	std::shared_ptr<awst::Expression> toAwst();

private:
	// ── toAwst shape rungs (SolNewExpression.cpp), in dispatch order ────
	std::shared_ptr<awst::Expression> handleNewBytes();
	std::shared_ptr<awst::Expression> allocationSize(uint64_t capacity);
	std::shared_ptr<awst::Expression> handleNewArray();
	/// `new C(...)`: inner appl-create with the backend's compiled child
	/// programs, MBR funding, and the [pay, __postInit] group when the child
	/// defers init.
	std::shared_ptr<awst::Expression> handleNewContract(
		solidity::frontend::ContractType const& _contractType);

	// ── handleNewContract stages, in emission order ─────────────────────
	/// `new C{salt: ...}` (CREATE2) has no AVM equivalent: log the error
	/// (no early exit — the create still lowers).
	void rejectCreate2Salt();
	/// --delegatable: a keyless never-used creator for the child: (helper id, its escrow).
	std::pair<std::shared_ptr<awst::Expression>, std::shared_ptr<awst::Expression>>
	createGhostCreator(std::shared_ptr<awst::Expression> _childMbr);
	/// Publish the child's program into its __cp_$delegate box (sent by G).
	void publishChildProgram(std::shared_ptr<awst::Expression> const& _ghost,
		std::shared_ptr<awst::Expression> const& _childId, std::vector<std::shared_ptr<awst::Expression>> const& _pages);
	/// Rekey the ghost creator to the child for good and delete the helper.
	void retireGhostCreator(std::shared_ptr<awst::Expression> const& _helperId,
		std::shared_ptr<awst::Expression> const& _ghost, std::shared_ptr<awst::Expression> const& _childId);
	/// Item `_item` of the backend's compiled program of Contract root
	/// `_contract`: the approval or clear pages (0, 1), extra program pages
	/// (2) or the state schema (3-6: global uints/bytes, local uints/bytes).
	std::shared_ptr<awst::Expression> compiledChild(std::string const& _contract, int _item);
	/// --child-programs-via-box: the child's box key (registers the child).
	std::shared_ptr<awst::Expression> childBoxKey(std::string const& _childName);
	/// The application whose boxes hold the child programs: the code app in a delegate copy, else none (this one).
	std::shared_ptr<awst::Expression> childBoxApp();
	std::shared_ptr<awst::Expression> childBoxLength(std::shared_ptr<awst::Expression> _key);
	/// The create of a non-delegatable box-provisioned child as raw itxn ops,
	/// its pages appended in a loop.
	void emitBoxChildCreate(awst::CreateInnerTransaction const& _create, std::string const& _childName);
	/// ApprovalProgramPages tuple: the compiled program's four pages, or the
	/// four runtime slices of the deployer-provisioned "__cp_<C>" box.
	std::shared_ptr<awst::TupleExpression> buildChildApprovalPages(
		std::string const& _childName, std::string const& _contract);
	/// Encode already-evaluated operands as the child's __postInit call.
	std::shared_ptr<awst::TupleExpression> buildChildArgs(
		ConstructorWirePlan const& wire, solidity::frontend::FunctionDefinition const* childCtor,
		std::vector<std::shared_ptr<awst::Expression>> values);
	/// Whether `_child`'s program creates delegate copies: it makes delegatecalls (--delegate-calls, or --self-calls for
	/// a contract that calls itself) and delegates or calls itself.
	bool childCreatesCopies(solidity::frontend::ContractDefinition const& _child) const;
	/// Whether `_child`, created by this program, publishes its program for delegatecalls: it is a target
	/// (--delegatable, or --self-calls for a contract that calls itself) and creates copies or
	/// --delegatable-children asks.
	bool childPublishes(solidity::frontend::ContractDefinition const& _child) const;
	/// Whether `_child` gets a creator of its own, rekeyed to it: it creates copies or publishes its program.
	bool childGetsOwnCreator(solidity::frontend::ContractDefinition const& _child) const;
	/// What creating `_contract` adds to its creator's minimum balance: the application, its extra pages and its
	/// state schema, from the backend's compiled program.
	std::shared_ptr<awst::Expression> creationDeposit(std::string const& _contract);
	/// What `_child`'s account is funded with (costs-the-escrow-pays.md): an account's minimum balance, the deposits
	/// of its declared storage and, when delegatable, of its published program (`_publishedLength` bytes; null: the
	/// largest it can be), for each `new` site of its code the deposit and the funding of what it creates, and an
	/// allowance for what it does after its construction. The sites one call can run more than once are not counted:
	/// they are named in `_uncounted`. `_creating`: the contracts whose funding is being computed.
	std::shared_ptr<awst::Expression> childFunding(solidity::frontend::ContractDefinition const& _child,
		std::shared_ptr<awst::Expression> _publishedLength, std::set<int64_t>& _creating,
		std::vector<std::string>& _uncounted);
	/// Fund the child's escrow with `_amount` from this one.
	void emitChildFunding(std::shared_ptr<awst::Expression> const& appId, std::shared_ptr<awst::Expression> _amount);
	/// Submit the [pay(value), __postInit(args)] group; the payment only when
	/// a value is sent or the constructor reads msg.value.
	void emitChildPostInit(
		std::shared_ptr<awst::Expression> appId,
		std::shared_ptr<awst::Expression> args,
		std::shared_ptr<awst::Expression> callValue,
		bool constructorReadsValue);
};

} // namespace puyasol::builder
