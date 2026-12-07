#pragma once

#include "builder/types/ScratchLayout.h"

#include <cstdint>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace puyasol::builder
{

enum class ContractAbi
{
	Arc4,
	Evm,
};

/// What a Solidity `address` is inside the program, set by the profile: the
/// 160-bit EVM value (AVM identities only at the boundary) or the 32-byte
/// AVM account end to end. One per profile: EVM ABI → Evm160, ARC4 → Account.
enum class AddressWidth
{
	Evm160,
	Account,
};

/// The target options as asked for: the driver fills them, and the builder reads them unchanged for every program
/// it builds. What they make of one program (its role, whether it is delegatable, has EVM calldata routes,
/// promotes memory, keeps the memory size) is decided per program in its plan (ProgramPlan,
/// CompilationSession::beginProgram). Builder services receive this through TypeMapper instead of consulting
/// mutable process-global switches.
struct TargetProfile
{
	/// Memory promotion asked for (not --no-memory-promotion); a program may still turn it off
	/// (ProgramPlan::memoryPromotion).
	bool memoryPromotion = true;
	/// --evm-selectors (implied by --contract-abi evm): expose Solidity/EVM
	/// keccak selectors to Solidity code while retaining ARC-4 selectors at the
	/// AVM application-call boundary. Opt-in because external function-pointer
	/// representation grows to carry both identities and observable selector
	/// values change.
	bool evmSelectors = false;
	/// --events evm: `emit` logs solc's topics and ABI data (the Yul log0-4
	/// layout) instead of an ARC-28 event (the default).
	bool evmEvents = false;
	/// ARC4 profile: also route EVM calldata ([keccak selector, ABI body]) to
	/// each method, for EVM-style low-level callers. Opt-in: ~50–100 B/method.
	/// Asked for; a copy may need the routes without it (ProgramPlan::evmCalldataRoutes).
	bool evmCalldataRoutes = false;
	/// Slot derivation (mapping entries, array/bytes data) hashes with sha256
	/// instead of keccak256: storage slots stop matching solc's numbers.
	bool storageHashSha256 = false;
	/// Wire protocol at the AVM application entry/return boundary. This does
	/// not alter Solidity `abi.*` expression semantics. The EVM profile also
	/// normalises ambient address identities (e.g. msg.sender/caller()) to the
	/// same 160-bit namespace used by decoded address arguments.
	ContractAbi contractAbi = ContractAbi::Arc4;
	AddressWidth addressWidth() const
	{
		return contractAbi == ContractAbi::Evm ? AddressWidth::Evm160 : AddressWidth::Account;
	}
	bool viaIRSequencing = false;
	/// solc --revert-strings strip: string reasons revert without payload;
	/// custom errors keep theirs, as solc does.
	bool stripRevertStrings = false;
	/// Explicit EVM environment inputs. Decimal uint256 strings are retained
	/// losslessly; coinbase is the 20-byte Solidity address.
	std::optional<std::string> evmChainId{};
	std::optional<std::string> evmBlockGasLimit{};
	std::optional<std::vector<uint8_t>> evmCoinbase{};
	/// Explicit acknowledgements for non-EVM behavior. EvmFeaturePolicy rejects
	/// every opt-in-eligible adaptation unless its stable CLI name is present.
	std::set<std::string> allowedEvmDivergences{};
	/// xchain account model (github.com/algorandfoundation/xchain-accounts):
	/// each 20-byte EVM identity E owns the LogicSig account whose program is
	/// the pinned template with E spliced at the placeholder —
	/// A(E) = sha512_256("Program" || prefix || E || suffix). When set (EVM
	/// profile only): native value transfers to 160-bit identities pay A(E)
	/// (and account reads of them read it), and a VERIFIED owner claim (in the
	/// note, XchainAccounts.h) is adopted as msg.sender. The EVM profile always
	/// has one: the default template unless --xchain-template names another.
	struct XchainAccounts
	{
		std::vector<uint8_t> programPrefix;
		std::vector<uint8_t> programSuffix;
	};
	std::optional<XchainAccounts> xchainAccounts{};

	/// `new C()` child approval programs load from a "__cp_<Child>" box
	/// provisioned by the deployer (via the synthesized __provisionChildProg
	/// method) instead of being embedded as template constants in the parent
	/// bytecode. Shaves the child's full size off the parent program — the
	/// only road when parent + embedded child exceeds the 16KB program cap
	/// but the parent alone fits. Only children created in __postInit can use
	/// this (boxes cannot exist before the app does).
	bool childProgramsViaBox = false;

	/// --delegatable: every program can be the target of a delegatecall (ExecutionContext.h): the deployer copies its
	/// runtime program into its own "__cp_$delegate" box, from which a caller creates a transient copy that runs
	/// against the caller's storage app, escrow, msg.sender and msg.value, carried in a verified Note envelope.
	/// One program can also be built so for --self-calls (ProgramPlan::published).
	bool delegatable = false;
	/// --delegate-calls: every program can make delegatecalls (`delegatecall`, Yul `delegatecall`, linked library
	/// calls): it creates the copies, which work on its boxes. One program can also be built so for --self-calls.
	bool delegateCalls = false;
	/// --self-calls: a contract that calls itself (`this.f()`) is built delegatable, that one alone. Without it
	/// (and without --delegatable) such a contract is an error: its copies change how it is deployed.
	bool selfCalls = false;
	/// --creation-runtime-separation: a contract whose construction is deferred to `__postInit` is built
	/// as two programs. `<C>` is its creation program (ProgramPlan::Role::Creation); `<C>__runtime` is what
	/// `__postInit` installs. Not for a delegatable contract, one that --child-programs-via-box applies to, or one
	/// that a compiled contract creates with `new`: those keep their one program.
	bool creationRuntimeSeparation = false;
	/// --delegatable-children: every contract created with `new` gets its own
	/// creator and publishes its program, so it can be a delegatecall target.
	/// Without it only children whose code delegates do (they need both).
	bool delegatableChildren = false;
	/// --link-library: libraries whose public and external functions (pure and
	/// view included) are called as DELEGATECALLs to their deployed app (a
	/// delegate copy of its published program, TMPL_LIB_<L>), as solc links
	/// them, instead of being inlined.
	std::set<std::string> linkedLibraryCalls{};
	/// --delegate-routes: a delegate copy runs the program box its target
	/// names for the calldata's selector ("__cp_r" ++ selector holds the box
	/// name), else "__cp_$delegate": a target too large for one program can
	/// publish several programs over one storage layout, each serving some
	/// selectors. Nothing on main produces them; the deployer writes the boxes.
	bool delegateRoutes = false;
	/// --reuse-delegate-copies: a DELEGATECALL reuses the copy an earlier call
	/// to the same target program created for this storage app (its id in the
	/// storage app's "__dlgc" ++ itob(code) ++ program box), instead of
	/// creating and deleting one per call: a transaction delegating many times
	/// (proxies, linked libraries) stays within the inner-transaction budget.
	bool reuseDelegateCopies = false;
	/// --reentrant-calls: re-entrant calls (A -> B -> A -> C -> A ...). A delegatable program runs the
	/// calls back into it in frame apps of its own code, one per depth (A, F1..F8, ReentryOverlay.h): a
	/// frame never writes another app's boxes; its storage writes go to copies in its own boxes
	/// (copy-on-write, indexed in "__ovx"), reads resolve through the frames above it to A, and each
	/// caller merges the frame below when its call-out returns. Every app call follows the target's
	/// "__reentry" chain to the first app not calling out (Note "prnt" ++ itob(target)); callees take a
	/// frame of A (A's family) naming A first in Applications as A.
	bool reentrantCalls = false;

	/// The memory pages asked for (--evm-memory-slots). A program's layout (TypeMapper::scratchLayout) also keeps the
	/// memory size when its Yul reads it.
	ScratchLayout scratchLayout{};
};

} // namespace puyasol::builder
