# chainwide-historical-diff

Replays the **real historical transaction sequence** of deployed, verified
contracts on two legs and diffs them: an **EVM leg** (py-evm, the oracle) and
an **AVM leg** (the same source compiled by puya-sol). Two families of lanes
share the corpus:

- **Oracle-backed lanes** run the AVM leg on avm-prover's oracle
  (go-algorand's evaluator over an in-memory ledger; no LocalNet): the
  per-contract `oracle_case.py`, the joint CCTP replay, the Uniswap V2 replay
  (`univ2/`), the ConditionalTokens replay (`pmctf/`) and the CTFExchange
  state-snapshot replay (`pmexch/`). `oracle_lane.sh` runs the per-contract
  cases, the CCTP v1 and v2 joint replays and the Uniswap V2 replay as the
  validation lane; `pmctf/run.sh` and `pmexch/run.sh` run on their own.
- **The LocalNet per-contract lane** (`replay.py`, `batch.py`, `evm_leg.py`,
  `avm_leg.py`, `differ.py`) fetches and replays one contract's history.

[`protocols/`](protocols/README.md) holds the compile inputs of multi-contract protocols
(Uniswap, Aave v4, CCTP, CCIP, folks-xchain, Polymarket) that the `chaindiff` size table measures.

See [Full validation](../../docs/src/content/docs/contributing/testing.md#full-validation) for every command a
change must pass, this lane included. Generated reports and per-run summaries
stay out of the repository; the case corpus, joint configurations, fixtures
and curated receipt corrections are tracked inputs.

## Setup

The AVM side runs on the system Python with the packages of `requirements-ci.txt`. The EVM side (every EVM leg, the
lanes' `build.py evm`, constructor recovery) runs in an environment of its own at `.evmvenv`, which is not tracked:

```bash
python3 -m venv .evmvenv                              # Python 3.12
.evmvenv/bin/pip install -r requirements-evm.txt      # py-evm, eth-tester, py-solc-x, web3
```

The EVM side compiles through solcx, which downloads each solc it needs into `~/.solcx` on first use: the version
puya-sol is built on (`chd_common.ORACLE_SOLC`) for a synthetic case and for a contract whose pragma was relaxed, and
the version a 0.8 contract was verified with for that contract.

The unit tests (`pytest -q test_*.py`) need no node and no oracle. Those that run the EVM side need the EVM
environment, and two read the cached CCTP histories (`cases/cctp_*`, fetched as the joint replay section shows);
where either is absent they are skipped, and the skip says what it needs. With both present none is skipped.

## Validation lane: `oracle_lane.sh`

The validation lane's oracle-backed replays (not `pmctf/`, `pmexch/` or `sp1_three_contracts.py`) on the current
`build/puya-sol`, one process at a time:

```bash
bash oracle_lane.sh [tag] [cases children cctp1 cctp2 univ2]   # tag defaults to "run"; steps default to all five
```

| step | what runs | passes when |
|---|---|---|
| `cases` | `oracle_case.py` then `differ.py` on selftest, pol, eul, vanry, permit2, usde, cd_cctp_minter, cd_cctp_messenger, cd_cctp_transmitter, cd_pm_ctfexchange, cd_pm_ctf | oracle exits 0 and the differ summary at the end of the line reads `✅ no divergences` (differ.py exits 0 either way) |
| `children` | `oracle_case.py <case> <opts>` then `differ.py`: syn_children_direct (`new C()`, then `{"child_box":true}`), syn_children (`--delegatable` by its `this.count()`: outer mode, a delegate copy per self-call), zk_worldid_impl and zk_privacypools_entry with `{"delegatable_proxy":true}` (~2 min) | oracle exits 0 and the differ summary reads `✅ no divergences` |
| `cctp1` | `refresh_cctp_artifacts.py`, then the CCTP v1 joint replay (`oracle_cctp_historical.py --convention-messages`, `cctp_evm_leg.py`, `cctp_joint_diff.py`) over the first 300 root calls | 300/300 statuses, `findings: 0` |
| `cctp2` | `build_v2_avm.py --address-config joint_config_v2.json`, then the same three with `--config joint_config_v2.json` | 300/300 statuses, `findings: 0` |
| `univ2` | `univ2/run.sh 300` (the Uniswap V2 slice, then the flash-swap slice) | exit 0 |

Environment:

- `LANE_OUT`: output directory (default `/tmp/oracle-lane`). Each case, child
  run, joint replay and the Uniswap V2 step appends one line to
  `$LANE_OUT/status-oracle-<tag>.txt`. Every step's executed opcode costs go to
  `$LANE_OUT/costs-<tag>.txt`, which the lane checks at the end against
  `tests/sizes/opcode-costs.txt` (`tests/sizes/costs.py --check`, the `costs:`
  line). The file ends with `ORACLE DONE`; per-step logs sit next to it. The joint steps delete their
  large `avm.json`/`evm.json` and keep `diff.json`.
- `AVM_PROVER_ROOT`: the avm-prover checkout (default
  `<repo>/avm-prover`); the oracle binary is
  `<prover-root>/oracle/avmoracle`.
- `AVM_ORACLE_BIN`: the oracle binary (default `<prover-root>/oracle/avmoracle`).
- `PUYA_SOL_EXTRA_ARGS`: compiler flags added to every compile of every step (for example
  `--creation-runtime-separation`; see the creation and runtime run in the testing guide).
- `EVM_PY`: the joint CCTP EVM leg's python (default
  `tests/chainwide-historical-diff/.evmvenv/bin/python`: py-evm, eth-tester,
  py-solc-x; `univ2/run.sh` and `pmctf/run.sh` use that path directly).

The `cases` and `children` steps run on tracked inputs only: besides the
CI cases, `permit2`, `usde`, `zk_worldid_impl` and `zk_privacypools_entry`
are tracked for this lane (about 4 MB together; not part of the CI lane). The
CCTP steps read the cached (untracked) `cases/cctp_*` and `cases/cctp2_*`
histories (about 65 MB of inputs, fetched with `fetch.py` as in the
cctp_minter example below); `cd_cctp_*` are their tracked short cuts. `pmctf/run.sh` is not a lane step (about half an hour); run it on
its own. `ci_oracle_lane.py` is the CI entry point over four tracked cases
(selftest, pol, vanry, eul): it fails on any real divergence, on any nonzero coverage bucket, on fewer replayed
transactions than the case's recorded floor, or on a failed `selftest.check`.

Unit tests (no network, no prover), from the repository root:

```bash
python3 -m pytest -q tests/chainwide-historical-diff/test_*.py
```

## Oracle-backed joint CCTP replay

`oracle_cctp_historical.py` replays the CCTP histories in one chronological
avm-prover ledger (v1: `cctp_transmitter`, `cctp_messenger`, `cctp_minter`;
v2 through `--config joint_config_v2.json`). The three contracts call
each other as real AVM inner application calls; trace-derived inner entries
are excluded from the root stream rather than executed twice.
`cctp_evm_leg.py` (EVM venv) replays the same stream on py-evm, and
`cctp_joint_diff.py` compares statuses three ways (mainnet receipt, AVM, EVM),
events and storage slots.

### Running the joint lanes

**EVM profile (2026-10-17).** Both joint lanes compile in the EVM profile
(see Artifacts). v1, first 300 roots (266 `receiveMessage`, 8 `depositForBurn`,
2 `replaceDepositForBurn`): 300/300 statuses, events identical in 299
transactions, 283 slots identical + 5 after address folding, 0 findings (the
validation lane's joint step). v2 (`build_v2_avm.py --address-config
joint_config_v2.json`, run with `--config joint_config_v2.json`):
MessageTransmitterV2 is 9,960 B, first 300 roots 300/300 statuses, events identical in 300 transactions,
31 slots identical + 4 folded, 0 findings.

Artifacts replay unpatched, and puya-sol identifies an app as
`bzero(24) ++ itob(app id)` (a calling app's `msg.sender`, a call target), not
by an address's low 64 bits. The v1 lane therefore runs with
`--convention-messages`:

- `refresh_cctp_artifacts.py` compiles `out_avm_joint/prepared.pre08.sol`: the
  0.7.6 source with the one arithmetic site 0.7 wraps (`TypedMemView.index`,
  `uint8(32 * 8)`) marked `unchecked` (`PRE08_SOURCE_PATCHES`; a site matched more than once stops the build), and
  MessageTransmitter with `--ensure-budget receiveMessage:45000` and
  `replaceMessage:45000` (`CCTP_ENSURE_BUDGET`);
- `--convention-messages` (`cctp_convention.py`) rewrites a configured contract's
  historical address inside signed messages to its app form and re-signs each
  attestation slot whose original signer is a historical attester with a
  deterministic harness key (keys drawn so their addresses sort like the
  historical ones; other slots keep their bytes). The constructor attester and
  `enableAttester`/`disableAttester` arguments use the harness addresses, and the
  report's `scope.attester_folds` lets `cctp_joint_diff.py` fold them back
  (event arguments, stored values, attester-keyed mapping slots);
- the USDC stand-in approval before a historical deposit names TokenMessenger
  by its app form (the spender its callee sees).

```bash
python3 refresh_cctp_artifacts.py
python3 oracle_cctp_historical.py cases --prover-root "$AVM_PROVER_ROOT" --continue-after-divergence \
    --convention-messages --output avm.json
.evmvenv/bin/python cctp_evm_leg.py cases --output evm.json
python3 cctp_joint_diff.py cases --avm avm.json --evm evm.json --output diff.json
```

`--continue-after-divergence` is not optional for a full window: without it
the driver stops at the first divergent row, and an identical-payload race
that is reclassified afterwards leaves a "N/N statuses match" summary that
covered N calls of the window (the console line says `INCOMPLETE: N of M root
calls not reached`). v2 runs the same commands after `build_v2_avm.py
--address-config joint_config_v2.json`, each with `--config
joint_config_v2.json`. `oracle_lane.sh` runs both over the first 300 roots.

### Current V2 source and scenarios

The V2 fixture pins Circle release `release-2025-10-01T154348`, commit
`4061786a5726bc05f99fcdb53b0985599f0dbaf7`, including its memview-sol and
OpenZeppelin submodules. MessageTransmitterV2, TokenMessengerV2 and TokenMinterV2
execute together with real inner application calls. The independent EVM leg
uses the original Solidity 0.7.6 sources with the implementation-constructor
initializer latch removed for direct deployment.

The AVM leg uses pre-0.8 source conversion (`build_v2_avm.py` patch P0, the
TypedMemView uint8 wrap), and direct deployment in place of proxy initialization. Its root-sender
model omits the origin-differs denylist branch. `--address-config` maps the four
configured contract addresses when materializing an address; signed message
bytes stay unchanged. USDC is StubERC20, whose fallback does not implement real
USDC burn logic. AVM value, log and resource limits still apply.

Use an upstream checkout at the pinned commit with its exact `lib/memview-sol`
and `lib/openzeppelin-contracts` submodules. `CCTP_SOLC07` is an absolute path
to the official Solidity 0.7.6 binary; `CCTP_SOURCE` is that checkout. Run from
the puya-sol repository root, choosing a new `CCTP_WORK` directory.

```sh
export PUYA_SOL_COMPILER="$PWD/build/puya-sol"
export PUYA_SOL_NO_SERVE=1
python3 tests/chainwide-historical-diff/prepare_cctp_release.py \
  "$CCTP_SOURCE" "$CCTP_WORK" --solc "$CCTP_SOLC07" \
  --revision 4061786a5726bc05f99fcdb53b0985599f0dbaf7
python3 tests/chainwide-historical-diff/build_v2_avm.py "$CCTP_WORK/cases" \
  --address-config "$CCTP_WORK/joint_config.json"
python3 tests/chainwide-historical-diff/refresh_cctp_artifacts.py cctp_minter \
  --cases "$CCTP_WORK/cases"
python3 tests/chainwide-historical-diff/oracle_cctp_historical.py "$CCTP_WORK/cases" \
  --config "$CCTP_WORK/joint_config.json" --prover-root "$AVM_PROVER_ROOT" \
  --output "$CCTP_WORK/avm.json"
```

Use a Python environment with py-evm, eth-tester and py-solc-x for the reference:

```sh
python3 tests/chainwide-historical-diff/cctp_evm_leg.py "$CCTP_WORK/cases" \
  --config "$CCTP_WORK/joint_config.json" \
  --original-source "$CCTP_SOURCE" --original-solc "$CCTP_SOLC07" \
  --output "$CCTP_WORK/evm.json"
python3 tests/chainwide-historical-diff/cctp_joint_diff.py "$CCTP_WORK/cases" \
  --config "$CCTP_WORK/joint_config.json" --avm "$CCTP_WORK/avm.json" \
  --evm "$CCTP_WORK/evm.json" --output "$CCTP_WORK/diff.json"
```

For the deterministic suite, choose a new `CCTP_SCENARIOS` directory:

```sh
python3 tests/chainwide-historical-diff/cctp_v2_scenarios.py \
  "$CCTP_WORK/cases" "$CCTP_WORK/joint_config.json" "$CCTP_SCENARIOS"
```

Run the same two legs on its `cases` and `joint_config.json`; pass
`--reference-evm-logs --expectations "$CCTP_SCENARIOS/expected.json"` to the
differ. The scenario format's legacy `hist_ok` field holds the explicit
expected result, not a historical receipt. Expected statuses are checked
directly; relayer-race normalization cannot waive a scenario failure.

`CCTP_PREFILL_SLOT_PAGES=1` predeclares existing slot pages for the known call
graph while retaining oracle resource checks.

### Artifacts

The lane registers `cases/<tag>/out_avm_joint/<Contract>.*` for
the three cases and `StubERC20` from the stub's source tag. Upgrade eras retain
their explicit `avm_artifact` directories. Joint builders compile in the EVM
profile with the xchain template (`refresh_cctp_artifacts.JOINT_LANE_ARGS`, the
chaindiff CCTP builds' flags): the driver sends every historical call as EVM
calldata (keccak selector + EVM ABI body; address carriers' low 160 bits) and
each deferred constructor through its `__postInit` lifecycle route from
`artifact-manifest.json`. Historical senders are not claimed through xchain:
an unclaimed caller's `msg.sender` is the low 160 bits of `txn Sender`, the
historical address itself. The ARC4 profile is no longer possible here: under
its account-wide addresses CCTP's `Message` library (`uint160(addr)`,
`abi.encodePacked(address)`) does not compile ([address width](../../docs/src/content/docs/evm/address-width.md)). The
per-contract lane (`replay.py`, `batch.py`, `run_subset.py`) keeps `out_avm`;
there is **no fallback** from `out_avm_joint` to `out_avm`. The driver
validates every registered artifact **before touching the prover**
(`check_joint_artifact`): the five artifact files exist; the compile is the
EVM profile (no ARC-56 methods beyond the lifecycle ones, lifecycle routes in
the manifest); every signature the replay will send (each case's historical
`sig`s, config-era `init_calls`, upgrade `init_sig`s, the stub's
`mint`/`approve`) has its keccak selector in the approval program and
`__postInit` takes the constructor's arity; and mutable storage is EVM-slot
backed (the audited CCTP immutables are named globals). With
`--creation-runtime-separation` (the manifest routes `__postInit` as an `UpdateApplication`), the selectors are
checked in `<Contract>__runtime.approval.teal`, whose four program files must exist; `__postInit` is then an
UpdateApplication carrying that runtime program (the request's `update_approval_program` /
`update_clear_state_program`), and the replay runs the runtime program from then on. This needs an oracle build
that accepts those fields. The EVM profile's
ARC-56 lists no events, so `cctp_joint_diff.py` types each event's ARC-28 log
from the verified ABI (`event_diff._event_arc4_type`, the compiler's Emit
lowering). Each failure names the artifact and the fix command:
`refresh_cctp_artifacts.py <tag>` for the single-file v1 cases (the stub
included; compile only), `build_v2_avm.py` for the multi-file v2 cases
(patches P0 pre-0.8 wrap, P1, P2, P3). `oracle_cctp_historical.py cases
[--config ...] --check-artifacts` runs only that check, without a prover, and
the report records the result under `scope.artifact_check`. This checks the
artifact profile and replay interface, not deployability or execution results.

### Driver model

The driver uses unified `Access` resources first and falls back to a pooled
16-transaction resource group when needed. Historical contract addresses keep
their exact signed 32-byte representation and map to their configured app IDs
(the joint config). Timestamp, round, sender, value, constructor order, and
receipt success/revert status are replayed.

### Opcode budget and funding

Every replayed call is handed a full 16-transaction group (the protocol's
**maximum pooled budget, 11,200 opcodes**) plus OpUp escalation and a
`fee=100_000` credit to pay for the ephemeral OpUp application calls. So a
green run means "nothing exceeded that envelope", NOT "fits in a default
budget". Each call record carries `cost`: the opcodes the compiled programs executed, from the oracle's
`app_costs` (null with an oracle that does not report them). `receiveMessage`
needs more than the pooled maximum, so it must buy budget through OpUp: v1 and
v2 compile the escalation in with `--ensure-budget` (v1: receiveMessage and
replaceMessage at `CCTP_ENSURE_BUDGET`, default 45000; v2: receiveMessage:45000,
sendMessage/depositForBurn/depositForBurnWithHook/mint/burn:20000), as a real
deployment would ship it. Sub-call budget is not separately bounded: the
figures are per root call with its whole inner-transaction tree included.

**Every run carries a budget profile.** Each OpUp escalation is an ephemeral
application create-and-delete (`ApplicationID 0`, `OnCompletion 5`) in the
inner-transaction tree, so the driver counts them per call and reports
`budget_profile` alongside the statuses. The counts reflect the budget
**requested** at the target, not consumed (the OpUp loop tops up to its
target); lowering `CCTP_ENSURE_BUDGET` until calls fail bounds the real
requirement. Only `receiveMessage` and `replaceDepositForBurn` need OpUp; the
deposit and admin surface runs inside the pooled group budget.

**App-account funding (minimum balance).** Every box a contract creates raises
its application account's minimum balance (2500 + 400 × (name + value) µAlgo),
and the prover sweeps that requirement as `eval.checkMinBalance` does: once
per top-level transaction, over the accounts the group touched through a
balance setter. Funding is environmental (a deployer tops the account up as
boxes grow), so each app account is created with 10¹² µAlgo
(`CCTP_APP_FUNDING` lowers it to probe MBR behaviour), recorded under
`scope.app_account_funding_microalgo`; the OpUp fee credit stays separate.

### Scope

The result is a **CCTP replay**, not a claim of full Ethereum-state
equivalence:

- USDC is the corpus' `StubERC20`. Before each historically successful
  `depositForBurn`, the runner records and performs a synthetic mint and
  approval. It does not prove historical USDC balances or allowances.
- The AVM driver compares receipt statuses; events and storage slots are
  compared by `cctp_joint_diff.py` against the EVM leg. EVM return data and
  full storage snapshots are not compared.
- Stale success labels in the Blockscout fixtures are overridden by
  explicitly listed Ethereum mainnet receipts (`MAINNET_RECEIPT_METADATA`, and
  `receipt_corrections.json`, chain-verified by `verify_receipts.py`); the
  cached fixture files remain untouched.

### Corrupt "ok" receipts inside duplicate-payload groups

A relayer race puts the SAME attested message on chain twice. CCTP's
`usedNonces` means the chain accepted exactly one of them — but the indexer
can report "ok" for both, and the replay (which accepts whichever copy it
sees first) then looks like it diverged.

The driver corrects this from evidence, never by assumption. Within a
byte-identical payload group whose outcome multiset does not match history,
an "ok" row whose receipt carries **zero logs** is corrected to failed: a
successful CCTP call always emits (Mint + Transfer + MintAndWithdraw +
MessageReceived), so a logless success is self-contradictory. Every
correction is recorded per row in `scope.zero_log_receipt_corrections` with
its hash and the evidence, alongside the hand-audited
`MAINNET_RECEIPT_METADATA` entries. The correction can only ever turn a
claimed success into a failure, only inside a duplicate group, and only with
the logs to prove it — guarded by three tests in
`test_oracle_cctp_historical.py`.

Worked example (transmitter calls 798/799, sourceDomain 3 nonce 682, three
minutes apart): 798's receipt has zero logs, 799's has all four, so the chain
rejected 798 and accepted 799 while the replay does the reverse. Ordering is
gas-environmental; neither leg models it.

Unit tests for the stream, corrections and address model live in
`test_oracle_cctp_historical.py`.

### Mid-history upgrades

A joint config may carry an `"upgrades"` list; each entry swaps a case's
implementation at its historical upgrade point, in stream order:

```json
"upgrades": [{
  "tag": "cctp2_transmitter",
  "block": 21500000, "txindex": 12, "ts": 1730000000,
  "hash": "0x<upgradeToAndCall txn>", "impl": "0x<new implementation>",
  "contract": "MessageTransmitterV2",
  "avm_artifact": "cctp2_transmitter/out_avm_v3",
  "abi": "cctp2_transmitter/abi_v3.json",
  "src": "cctp2_transmitter/src_v3",
  "multifile": null,
  "ctor_args": [],
  "init_sig": "initializeV3(address)", "init_args": [{"__dep__": "0x..."}],
  "sender": "0x<historical upgrade sender>"
}]
```

- **AVM leg**: the app spec is re-registered with the new artifact's approval
  program — boxes and globals persist, which is byte-for-byte what an
  admin-signed native `UpdateApplication` does. The era's
  ARC-56 switches with it, so later calls encode against the live
  implementation.
- **EVM leg**: the new implementation is compiled and scratch-deployed in
  phase A (its constructor runs, baking immutables into the runtime code);
  at the upgrade point the chain is rebuilt with that code at the historical
  address, storage preserved — the same snapshot mechanism as re-homing.
- **Both legs** then replay `init_sig`/`init_args` (the historical
  `upgradeToAndCall` embedded calldata), and the differ merges the new era's
  ARC-56 events and solc ABI into its decode indexes.

**Harvesting is automatic.** `fetch.py` scans the proxy's
`Upgraded(address)` logs whenever `--source-from` is given (opt-in via
`--upgrades` otherwise; both indexed and non-indexed event forms are parsed
— OZ vs the older Zeppelin AdminUpgradeabilityProxy, e.g. USDC). Every
event up to and including the first attachment of the `--source-from`
implementation is the initial era — the attachment can post-date the
creation block on factory-deployed proxies (CCTP v2), and treating it as an
upgrade would double-replay initialize. Later in-window events are
materialized into `cases/<tag>/upgrade_<i>/` (source tree, ABI, ctor args,
the upgrade txn's calls into the proxy) and recorded in
`cases/<tag>/upgrades.json`; a direct `upgradeTo`/`upgradeToAndCall` txlist
scan backstops logless hosts. Then:

```bash
python3 gen_upgrades.py <tag> \
    --into joint_config_X.json
```

decodes each era's init calldata and ctor args into marker form, compiles
the era into `upgrade_<i>/out_avm` as the joint lane compiles its case, and
merges ready-to-run entries into the joint config. The compile is the EVM
profile with the xchain template and slot storage, plus the case's
`--ensure-budget` entry points: a single file through
`refresh_cctp_artifacts.compile_case`, a source tree through
`build_v2_avm.compile_tree` (without that script's source patches). An
unverified era aborts the generator — the replay cannot cross an upgrade
whose source is unknown; narrow the window instead.

`selftest_joint_upgrade.py` proves the path end-to-end with a synthetic
two-era contract whose upgrade changes all three lanes (a V2-only revert, a
V2-only event, doubled credits in storage), through BOTH the hand-written
config and the fetch-shaped `upgrades.json` → `gen_upgrades.py` pipeline;
it must finish with 0 findings. It takes about 30 s and needs no node (the
AVM leg runs on the oracle: `AVM_PROVER_ROOT`).

## Oracle-backed Uniswap V2 replay (`univ2/`)

The chainwide-diff branch's Uniswap V2 replay (`uniswap-v2-chaindiff/`: LocalNet + py-evm, 1.24 M roots) brought to
avm-prover's oracle on a short slice. Both legs start empty and replay the same translated roots (the branch's
`replay_common.py` translation, kept in `univ2/common.py`: ETH router functions → WETH9 token functions, permits
→ approvals, contract senders through a `ReplayRouter` stand-in, transfers into pairs from the call trees); mainnet
decides only whether a root is committed (succeeded) or evaluated (reverted). Sources and flags come from
`protocols/uniswap-v2`.

- `make_slice.py SOURCE_DIR` cuts `univ2/fixture/` from the branch's fetched data: the first roots up to the 300th
  EOA root (1,117 roots, block 10,091,969; 82 pairs, 69 tokens; ~300 KB). `--pairs-of-roots` cuts a pair-filtered
  slice instead (both legs replay the same subset); it reports whether the chosen pairs' history is closed (no
  dropped transaction touches them: the slice's pool state is then mainnet's), `--closed` grows the chosen pairs
  until it is, and `--expect I ...` writes those roots' mainnet status and output to `expect.json`.
- `build.py avm` / `build.py evm` (EVM venv): puya-sol with the builds' flags plus the size corpus's research
  divergences; solc 0.8.39 (`chd_common.ORACLE_SOLC`, the version puya-sol is built on) on the port, at the
  verified settings (999,999 runs, istanbul).
- `evm_leg.py` (EVM venv): py-evm in memory, every contract at its replay identity (12 zero bytes ++ app id).
- `oracle_leg.py`: tokens, the factory and both routers created and initialized as app 9001 in a scratch ledger,
  imported at fixed ids (tokens 20000+, factory 19000, routers 19001/19002, ReplayRouters 30000+); the factory's
  `__cp_UniswapV2Pair` box is seeded with the pair's compiled program, so `new UniswapV2Pair()` runs
  for real (pairs get ids from 100001). A ReplayRouter (`--delegatable`) is created by a fresh creator, its runtime
  program streamed into `__cp_$delegate`, the creator rekeyed to it, and three re-entry frames set up (router case
  `0xfffffffe`). Each root runs as an inner call of app 9001 in a 16-transaction group; the apps a call's calldata
  names (plus the factory and the pairs of its named tokens) are referenced up front, and boxes, apps, accounts and
  I/O budget the oracle's panics ask for are added (`Leg.with_resources`, legacy references packed over the group).
- `diff.py`: status, return data and events per emitter per root, pairs read as their mainnet pair on each leg.
- `expect.py`: for a fixture with `expect.json`, both legs against mainnet: each named root's status and return
  data (read back to mainnet addresses) must equal mainnet's.
- `run.sh [LIMIT]` runs everything (LIMIT applies to the main slice); `UNI_CONTRACT_ROOTS=0` skips contract roots
  on both legs.

Flash swap (`univ2/fixture_flash/`, 6 roots, ~4 KB): the first successful mainnet flash swap whose pair's history
is closed and short, pair `0x9414d373…` (token `0x8ba6dcc6…`/WETH, created at block 10,097,010). Cut with
`make_slice.py SOURCE_DIR --until-root 11415 --pairs-of-roots 11415 --closed --expect 11412 11413 11414 11415 --out
fixture_flash`: the pair's creation (`addLiquidityETH` from a contract), one EOA swap, then tx `0x6cfa66af…`
(block 10,098,683) from bot `0x264a9b27…`: `sync`, `token0`, `getReserves`, and `swap(0, 0.0536 WETH, bot, 96-byte
data)` whose `uniswapV2Call` repays 13,793,108 token units inside the call (the tree's transfer, made by the bot's
ReplayRouter from its re-entry frame). The callback receiver is the ReplayRouter stand-in, not the bot's code
(unverified). `expect.json` checks the four roots of the flash transaction against mainnet: `getReserves` equal to
mainnet's (reserves and `blockTimestampLast`) shows the swap's K check ran on mainnet's reserves. `oracle_leg.py` re-applies
the box-access flags a `--delegatable` program sets at creation when it imports app 9001, and offers a repeated
invalid-box miss under every app the call reaches (the error names the running frame, not the box's owner). `run.sh`
replays it after the main slice with the same programs (`out/flash/`; `UNI_FLASH=0` skips it; ~15 s of legs).
Result (2026-10-17): 6 match, 0 findings, mainnet check 4 roots x 2 legs 0 mismatches.

Result (2026-10-17, same build): the 1,117-root slice, contract roots included: 967 match, 150 revert on both
legs, 0 findings (21.5 min). Every AVM revert is a contract assert (router slippage,
`ds-math-sub-underflow`, `EXPIRED`), not a harness failure; reverts are compared by status only (the oracle returns
no logs for a rejected call). The slice has no successful flash swap; `fixture_flash`
covers one.

Both joint lanes (`univ2/`, `pmctf/`) share `lanes.py`: the two legs' program builds, the EVM leg's records, the
diffs' event decoders and `GROUP_LIMITS` (AVM platform-limit errors, reported apart from findings).

## Oracle-backed ConditionalTokens replay (`pmctf/`)

`cases/cd_pm_ctf` replays only the CTF's direct calls (`prepareCondition`). On Polygon nearly all of its traffic is
internal: `splitPosition` / `mergePositions` from FPMM market makers, ERC-1155 transfers between makers and proxy
wallets, `redeemPositions` from proxy wallets, `reportPayouts` from oracle contracts. `pmctf/` replays that traffic
as real history: every call FRAME into the CTF (0x4d97…6045), at any depth, of every transaction that made it emit
a log from its deployment (block 4,023,686) to block 6,359,999 (2,372 transactions; the first resolution is at
6,205,069, the first redemption at 6,233,711). Same program as the per-contract case (`cd_pm_ctf/prepared.sol`).

- `fetch.py` (JSON-RPC; Blockscout's API is behind a Cloudflare challenge): parents from `eth_getLogs` on Tenderly's
  public gateway (100,000-block ranges; drpc's free tier allows 100), each traced on drpc with `callTracer`
  (`withLog`): a frame keeps its sender, calldata, own error, whether a reverting frame above undid it, the CTF's
  sub-calls, and its subtree's logs. Raw answers cached in `$PMCTF_RAW`; `fixture/frames.jsonl.gz` (7,546 frames,
  650 KB) is the tracked input.
- `common.py`: each frame is a top-level call from its own msg.sender, in mainnet order. The CTF (app 9001) and one
  collateral stand-in per collateral token (9002 USDC 0x2791…, 9003 0x5fab…; `standins/CollateralStandIn.sol`) are
  apps at identity 12 zero bytes ++ app id on both legs; every other address keeps its mainnet identity (AVM sender:
  12 derived bytes ++ the mainnet address, whose EVM-ABI msg.sender is the low 20 bytes), so condition and
  collection ids equal mainnet's. Position ids name the stand-in: calldata ids are rewritten through a map computed
  from CTHelpers' own derivation (alt_bn128 point per index set), checked against every id in the window's mainnet
  transfer logs (6,864, none unmapped).
- Stand-ins, documented deviations: callers are not deployed, so no receiver callback (`onERC1155Received` /
  `onERC1155BatchReceived`) runs on either leg (`isContract` is false); the collateral stand-in credits a
  `transferFrom` sender its shortfall (logged as a mint) and checks no allowance, while `transfer` (the CTF paying a
  merge or redemption) is strict: the CTF can only pay out what replayed splits put in.
- `evm_leg.py` (EVM venv; py-evm, solc 0.8.39, 200 runs, petersburg) and `oracle_leg.py` (avm-prover's oracle through
  `oracle_case.OracleLane`: 16-txn groups, OpUp amplification, reference discovery; stand-ins imported as
  `oracle_case.DepApp`, so collateral transfers are inner app calls) commit what mainnet kept and evaluate the rest
  (STATICCALL `balanceOfBatch` reads); then 1,064 read-only probes: the CTF balance of every (holder, position) the
  window's transfer logs name, and every condition's payout denominator and slot count.
- `diff.py`: findings = per frame status, return data, events per emitter (CTF and stand-ins), plus the probes.
  Fidelity (EVM leg vs mainnet: status, return data, CTF events with ids translated) is reported apart.
- `run.sh [LIMIT]` runs build, both legs and the diff (outputs in `$PMCTF_OUT`, default `/tmp/pm-ctf/out`).

Result (2026-10-17, an uncommitted local build; compiler commit not recorded): 7,546 frames match, 0 findings
(1,648 `splitPosition`, 527 `mergePositions`, 60 `redeemPositions` of which 51 pay collateral, 4 `reportPayouts`,
41 `prepareCondition`, 1,904 `safeTransferFrom`, 274 `safeBatchTransferFrom`, 940 `setApprovalForAll`, 2,148
`balanceOfBatch` reads); 10,748 events compared (3,113 collateral Transfers); 1,064 probes match; every frame
matches mainnet. EVM leg 2 min, AVM leg 26 min (2,235 amplified calls). Not covered: frames of transactions that
made the CTF emit nothing (reverted direct calls), and the exchange era (CTFExchange / NegRiskAdapter, from 2022):
a later window needs a state snapshot or a replay from deployment.

## Oracle-backed CTFExchange state-snapshot replay (`pmexch/`)

`pmctf/` replays the ConditionalTokens from its deployment; the exchange era (Polymarket's CTFExchange 0x4bfb…982e,
from 2022) is out of reach that way. `pmexch/` starts from a STATE SNAPSHOT instead: a window of real exchange
traffic, both legs seeded with the pre-window storage mainnet held for every slot the window touches.

- `fetch.py` (JSON-RPC, drpc; raw answers cached in `$PMEXCH_RAW`, default `/tmp/pm-exch/raw`): every
  transaction with an exchange log in blocks [56,000,000, 56,010,000) (April 2024: 329 transactions, all
  `matchOrders` from the operator contract 0x56c7…e113), each traced with `callTracer` (the frames: calls into the
  exchange, their logs and outputs), `prestateTracer` (every slot read or written, before the transaction) and its
  `diffMode` (the slots changed and their new values). Kept: the exchange, the CTF and USDC.e. Every kept slot is
  attributed to its variable and keys (`common.LAYOUTS`; solc's derivations recomputed over the words the
  transaction carried): 3,053 slots seeded, 0 unattributed. Per transaction the fixture also keeps its `drift` (kept
  slots that traffic outside the window changed since the window's own last write: 261 slots before 167
  transactions, re-seeded on both legs) and mainnet's post-state. `fixture/` is ~650 KB.
- `build.py prepare`: the replay port, identical on both legs. One address space (contracts at 12 zero bytes ++ app
  id, every other address its mainnet self), so the three hashes that name a contract's mainnet address are kept
  mainnet's: the EIP-712 domain separator (chain 137, verifyingContract 0x4bfb…982e), the CTF's position ids (the
  collateral stand-in hashes as USDC.e 0x2791…4174) and the proxy / Safe wallet CREATE2 addresses (the factories'
  `getImplementation()` / `masterCopy()` answers as constants; the stored factory addresses stay mainnet's). The
  exchange constructor's `approve(ctf, max)` is dropped (the allowance is seeded; a `--reentrant-calls` program
  cannot call out before its re-entry frames exist). Signed orders therefore verify unmodified: EOA, POLY_PROXY and
  POLY_GNOSIS_SAFE signatures all replay (none skipped; no EIP-1271 path in this exchange).
- Programs: the verified exchange (`cases/cd_pm_ctfexchange/src`, 13,411 B on the AVM: the chaindiff
  `polymarket-v2` build is the v2 exchange, a different contract), the CTF's 0.8 port (`cases/cd_pm_ctf`) and
  `standins/USDCStandIn.sol` (UChildERC20's semantics and slots: balances 0, allowances 1, blocklist 12, pause 13).
  AVM flags: `--contract-abi evm --codegen legacy --evm-chain-id 137`, the research divergences, and the re-entry
  family: the CTF calls the exchange back (`onERC1155Received` / `BatchReceived`) while the exchange calls it, so the
  exchange is `--delegatable --reentrant-calls` (three re-entry frames) and the CTF and stand-in `--reentrant-calls`.
- `evm_leg.py` (py-evm) and `oracle_leg.py` (avm-prover's oracle, univ2's deployment and resource packing; each frame
  an inner call of app 9001 from the sender's replay account, OpUp inner calls added in steps on budget errors):
  seed, then per transaction its drift, its frames (top-level exchange calls; the callbacks run inside them), and
  the words of every slot mainnet changed. The AVM leg re-syncs a transaction's words that differ from mainnet's
  (always a platform-limited frame here) before the next one, so a divergence is counted once.
- `diff.py`: findings = per frame status, return data, events per emitter; per transaction the changed words; at
  the end every window slot. Platform limits (`lanes.GROUP_LIMITS`) and their transactions' words are reported apart.
  Fidelity: the EVM leg against mainnet (status, logs with identities translated, post-state words).

Result (2026-10-18, an uncommitted local build, compiler commit not recorded; fixture above): 329 frames, 274 match, 0
findings; 55 AVM platform limits (30 opcode budget: a split / merge's alt_bn128 collection ids exceed the ~180k a
16-txn group can pool, 20 `logs too large` (> 1,024 B of event logs in one app call: matches with many makers), 5
calldata > 4,096 B per argument); 2,593 changed-slot words match (971 of the 55 platform-limited transactions
apart), 3,052 window slots match at the end. 3,304 events compared (794 stand-in Transfer, 648 Approval, 589 CTF
TransferSingle, 589 OrderFilled, 274 OrdersMatched, 205 TransferBatch, 189 PositionSplit, 16 PositionsMerge).
Fidelity: all 329 frames and 3,564 changed-slot words of the EVM leg equal mainnet's. EVM leg ~40 s, AVM leg ~33 min.
Not covered: NegRiskCtfExchange / NegRiskAdapter traffic (another state set), exchange calls that emitted nothing.

## Oracle-backed per-contract replay (no LocalNet)

`oracle_case.py` is the per-contract AVM leg on avm-prover's canonical oracle
(go-algorand's own evaluator over an in-memory ledger) instead of LocalNet.
Same inputs, same compile path (avm_leg's, so `PUYA_SOL_EXTRA_ARGS` applies
the same way), same `avm_results.json` shape — `differ.py` runs unchanged:

```bash
python3 oracle_case.py cases/vanry && python3 differ.py cases/vanry
python3 oracle_case.py cases/eul && python3 differ.py cases/eul
python3 oracle_case.py cases/pol && python3 differ.py cases/pol
# the JSON opts are avm_leg's (skips / time_base / deployment_time)
python3 oracle_case.py cases/pol '{"skips": ["7"]}'
# binary: --oracle PATH, $AVM_ORACLE_BIN, else <prover-root>/oracle/avmoracle;
# prover root: --prover-root PATH, $AVM_PROVER_ROOT, else <repo>/avm-prover
```

What is hermetic:

- **Time.** `latest_timestamp` is pinned per request from the shared schedule
  (the EVM leg's recorded `time_base`/`deployment_time`, else the history's own
  instants), so a time-gated history (`eul`) replays at its true epoch no
  matter what ran before. Nothing ratchets.
- **State.** One fresh oracle ledger per run; a failed attempt (resource
  discovery, budget escalation) commits nothing. No shared node, funding or
  signatures; the creator is the historical creator.
- **Storage reading.** The same readers as the LocalNet lane, through
  `chd_box_source.OracleBoxSource` (`AlgodBoxSource` is the LocalNet source).

What still differs from the LocalNet lane, by construction:

- Every call runs in a full 16-txn group with 15 *executed* helper calls
  (OpUp helper twins as oracle apps 8001/8002): plain first, then
  OpUp-amplified on a budget error, the same two tiers `framework.call` uses.
  Box references are discovered from the oracle's `invalid Box reference`
  panics and packed across the group; spare slots carry empty refs for I/O
  budget.
- `block.number` is a small counter (+2 per call, like LocalNet's seal + call),
  not the historical height, and chain-id-derived values differ from both
  LocalNet and py-evm (the same `_NOISE_SIG_RE` noise class).
- Dependency contracts replay here too. Each one in `meta.dep_ctors` is
  compiled and initialised in a scratch ledger as app 9001 (the only id the
  oracle creates), then imported into the ledger of the contract under test as
  a callable app 9002+ (`OracleState.absorb_current_as`), with avm_leg's
  build-flag rule (a routing dependency takes its CALLER's wire ABI, a
  tape-driven stand-in keeps the ARC-4 profile that exposes `__load`/`__seek`).
  Per-call `results[i].inner_apps` counts observed inner application calls by
  app ID (a rejected group may not expose its inner tree). A recorded answer
  tape's `__seek(start,end)` rides in the replayed call's own group, so a
  rejected call rolls the cursor back with it; answers for skipped
  transactions are not loaded.
- `new C()` children are real inner apps: declared in every later group,
  their escrows funded, their boxes attributed (the panic's running app names a
  box of an app created earlier in the same group), and folded `CH<n>` in
  creation order, the EVM leg's CREATE ordinals. Once 9001 exists the ledger's
  counter starts at 100,000, clear of the dependency ids. `'{"child_box": true}'`
  replays a `--child-programs-via-box` build: every `__cp_<C>` box of the
  manifest's `childPrograms` streamed through `__provisionChildProg` before
  `__postInit`, as `framework.deploy` does.
- A `--delegatable` program (by its flags, a `this.f()` self-call, or
  `'{"delegatable": true}'`) runs in **outer mode**: the oracle re-derives app
  9001's params from every whole-group request (creator = the request's
  sender, the creation-time `AppFamilyBoxAccess`/`AppForeignBoxReads` dropped),
  and an app imported from a scratch ledger keeps 9001 in whatever its
  constructor stored (a UUPS `__self`), so the app is instead created by an
  inner ApplicationCreate from a program at 9001 that reads the programs out
  of its own boxes (fresh creator, deployer in Accounts, `__cp_$delegate`
  published, creator rekeyed to the app), and every call is forwarded by a
  program at 9001 as an inner call sent by the replayed account (rekeyed to
  9001; the group's own transactions come from a plain pool account, since
  whole-group execution checks each top-level authorizer). Delegate copies are
  created, called and deleted inside the call; their events are folded into
  the caller's before its return record (`framework.call._delegated_logs`; the
  oracle reports no Note, so a copy is an app that does not outlive the group).
  `'{"delegatable_proxy": true}'` (or `CHD_DELEGATABLE_PROXY=1`) on a proxy case
  puts avm_leg's `ChdErc1967Proxy` in front of the implementation (its
  constructor runs), both `--delegatable`. `--delegate-routes` builds replay
  with the default route.
- A creation program (`--creation-runtime-separation`, through `PUYA_SOL_EXTRA_ARGS`): `__postInit` is an
  UpdateApplication carrying `<C>__runtime` (the request's `update_approval_program` /
  `update_clear_state_program`), and the lane runs the runtime program from then on; `<C>__runtime` is then not
  a delegate program. Outer mode refuses a pair.
- `cases/syn_children` and `cases/syn_children_direct` are SYNTHETIC
  (`synthetic_children.py`, EVM venv; selftest-style): a factory creating a
  child in its constructor and three more during the replay, routing calls into
  them (the child checks its caller), two reverts, views reading them back and
  events naming them. No historical case had runtime children with clean
  replayable history (pm_negriskadapter creates one in its constructor, but its
  stub ERC20 stand-ins answer their own app id as a small uint and 33/37
  transactions revert).
- Not covered (refused loudly, never approximated): linked libraries
  (`TMPL_LIB_*`, `--link-library`) and any other unresolved deployment
  template, a dependency whose constructor creates apps (only its own state is
  imported), box-provisioned grandchildren, route programs beyond the default
  (`--delegate-routes` route boxes need a builds config), events of copies kept
  across calls (`--reuse-delegate-copies`), and a stand-in still carrying the
  pre-selector answer tape (`python3 fetch.py --refresh-stubs <tag>` regenerates
  it — `avm_leg.py` requires the same tape). `CHD_ORACLE_NO_DEPS=1` restores the
  old refusal for a sweep that does not want to pay for dependency deploys.
  `replay.py`'s platform-limit re-skip loop still drives only `avm_leg.py`.

The app's global state schema is the compiled ARC-56 declaration padded up to
framework.deploy's 16/16 floor, not a flat 16/16.

`cases/selftest` must pass `selftest.check` on this lane too (every storage
shape populated on both legs: `python3 oracle_case.py cases/selftest` then
`differ.py`; the case is synthesised once by `selftest.py` under the EVM venv).
Residual differences from a LocalNet run are the documented noise classes
only: chain-id-derived values, and height-parameterized getters answering for
each run's own rounds.

## LocalNet per-contract replay

The AVM leg here deploys on LocalNet and drives the same decoded call sequence
with the same (mapped) senders. Storage is solc's flat `uint256 slot →
bytes32` space backed by boxes ([storage format](../../docs/src/content/docs/internals/storage-format.md)),
so the storage diff is *slot-for-slot*: the same layout on both legs, not
name-based alignment.

The chain itself is **not** the oracle — it is (a) a source of realistic inputs
(real call sequences, real senders, real argument distributions, real revert
paths, long-horizon state) and (b) a **closed-world filter**: any txn whose
local-EVM status disagrees with its historical receipt status must have touched
external state (other contracts, balances, block env) and is skipped
**symmetrically on both legs**, keeping the two states in lockstep.

### Why this finds bugs ordinary fuzzing misses

- Long-horizon state: thousands of organic txns grow arrays/checkpoints/boxes
  far beyond what generated sequences reach.
- Real orderings (approve→transferFrom races, dust amounts, max-uint approvals).
- Real revert paths: the per-contract differ compares rejection status, not
  byte-identical revert payloads (the two backends expose different diagnostics).
- Real constructor args and real hardcoded-address interactions.

### Usage

```bash
# one-shot: fetch (cached) + replay + diff
python3 replay.py pepe --host eth.blockscout.com \
    --address 0x6982508145454Ce325dDbE47a25d4ec3d2311933 --max-txns 300

# pieces
python3 fetch.py eth.blockscout.com 0x6982...1933 pepe --max-txns 300
python3 replay.py pepe            # uses cases/pepe/

# storage is always the flat EVM slot space in boxes, diffed SLOT-FOR-SLOT
# (chd_slot_reader). Universal EVM memory mode is not currently available.
python3 replay.py usde
python3 batch.py --max-txns 200 --only usde,degen

# LocalNet clock note: each replay ratchets the dev-mode clock forward and it
# never comes back (see "Scope & constraints"). Resetting LocalNet rewinds it but
# deletes ALL apps and state: use a disposable LocalNet, never a shared one.

# INTERNAL (contract-to-contract) CALLS merged into the stream — for a
# router-traded token this is most of the real traffic (see below).
python3 fetch.py eth.blockscout.com 0x6982...1933 pepe --max-txns 200 --internal

# Known router/parent cases can seed value-free internal calls directly.
# The optional final number caps matches from each case/selector, and coverage
# (including unavailable parent traces) is persisted in case.json. Fetch the
# named parent cases first; their cached transaction lists supply the hashes.
python3 fetch.py eth.blockscout.com 0xc492...e907 cctp_minter \
    --max-txns 200 --internal --internal-parents 12 \
    --script-deps --script-traces 0 --relax-pre08 \
    --parent-case-selector cctp_messenger:0x6fd3504e:4 \
    --parent-case-selector cctp_transmitter:0x57ecfd28:8

# candidate harvesting: by holders (default) or by protocol TVL
python3 harvest.py --tokens ERC-20
python3 harvest.py --tvl 40

# self-test the STORAGE DIFFER on a synthetic contract (no network)
.evmvenv/bin/python selftest.py

# re-run a chosen list of fetched cases on the current binary and compare each
# fresh report with the stored one (snapshotted to <out>/prev/ first)
python3 run_subset.py /tmp/subset pepe,usde,permit2

# compile the CCTP v1 joint-lane artifacts (EVM profile + xchain template) into
# out_avm_joint, separate from per-contract out_avm — compile only
python3 refresh_cctp_artifacts.py            # cctp_transmitter cctp_messenger cctp_minter
```

`selftest.py` exists because a real history only exercises the storage shapes
that contract happens to use, and a map both legs read as *empty* looks
identical to a map both legs read *correctly*. It replays a synthetic contract
whose calls are guaranteed to populate every shape the readers claim to
support — scalar, nested, struct- and array-valued mappings — and fails if any
of them comes back empty.

Requires: LocalNet running, `build/puya-sol` built, and the
`.evmvenv` venv (web3/eth-tester/py-solc-x) —
the EVM leg runs under that interpreter as a subprocess.

Static calls warn about the accepted lack of cross-contract read-only
enforcement; the warning does not mean that AVM enforces the EVM guarantee.
Other call adaptations retain their own policy requirements.

## Architecture

```
fetch_rpc.py JSON-RPC fallback when the Blockscout API is unreachable (Cloudflare challenge): direct calls found
             through the contract's own logs (100-block eth_getLogs windows from the deployment block), an
             Etherscan-style verification JSON and a 0.8 port as prepared.sol. cd_pm_ctf (ConditionalTokens,
             Polygon: 33 direct prepareCondition calls, 534 probes, 0 divergences; internal calls not covered).
fetch.py     Blockscout (keyless): verified source (single- or MULTI-file tree
             + remappings) + ABI + constructor args + the contract's own
             verified solc settings + ASCENDING txn history. Optionally
             (--internal) merges contract-to-contract CALLS recovered from
             per-transaction traces, and fetches+stores CONSTRUCTOR
             DEPENDENCIES (verified contracts the ctor args point at).
             → cases/<tag>/{case.json, source.sol, prepared.sol, src/, deps/}
evm_leg.py   [.evmvenv python] decode ctor+txn calldata via ABI → address
             registry → replay on eth-tester (multi-sender, time_travel) with
             an internal closed-world convergence loop (local status vs
             historical receipt status; mismatch → skip → rerun; fast).
             → registry.json, calls.json, evm_results.json
avm_leg.py   compile prepared.sol with puya-sol, deploy on LocalNet (real ctor
             args), fund one Algorand account per historical sender
             (deterministic keys), replay the same calls (per-call
             localnet.account swap → true multi-sender), sim-first to capture
             reverts safely, execute to commit. Platform-limit failures
             (opcode/box budgets) are reported for symmetric re-skip.
             → avm_results.json
chd_slot_reader.py
             rebuilds a slot→word map from the app's page boxes (a 32-byte
             name: the page's first slot, 64 slots per box; a hashed page
             holds only its stored range after a start byte), then walks solc's OWN storageLayout with the
             same forward keccak derivations the EVM reader uses. Output shape
             is identical to the EVM leg's, so differ.py compares them
             unchanged — and coverage is stronger, because pages
             enumerate every nonzero slot rather than only derivable names.
differ.py    per-txn status/return/event diff + periodic zero-arg-getter state
             snapshots + final snapshot; address values canonicalised to
             registry symbols («i», «C»=creator, «Z»=zero, «self»); known-noise
             whitelist (e.g. DOMAIN_SEPARATOR()). Events are scoped to the
             contract under test on both legs; dependency-app logs are not
             mixed into the target contract's result.
replay.py    orchestrator: evm_leg ⇄ avm_leg loop (an AVM platform-limit skip
             re-runs the EVM leg with that txn excluded so states stay in
             lockstep) → differ → cases/<tag>/report.json
```

## Address model

Every historical address is mapped through one registry, applied identically to
constructor args, call args, senders, return values and event args:

- **creator** → each leg's default deployer (`«C»`) — so `owner = msg.sender`
  contracts keep working.
- **senders** (any address that ever sent a txn, incl. contracts like DEX
  pairs — locally they're just funded EOAs/accounts with deterministic keys)
  → `«0»,«1»,…`.
- **arg-only addresses** (appear only inside calldata) → deterministic content
  addresses `«10000+»`.
- zero address → `«Z»`; the contract itself → `«self»`.

The same logical symbol resolves to each leg's concrete form on input and is
folded back to the symbol on output, so diffs compare symbols, never raw
chain-specific addresses.

## Internal (contract-to-contract) calls

`fetch.py --internal`. For a token that trades on a DEX, most state evolution
arrives as calls from a router or pair, invisible to `txlist`, which lists
only EOA-initiated transactions. The address-level internal-txn APIs do not
help: they return `input: "0x"`, and explorers index "internal transactions"
as **value-moving traces only**. The **per-transaction** endpoint
`/api/v2/transactions/{hash}/raw-trace` does carry calldata, in Parity form
(`action:{from,to,input,value,callType}`, `traceAddress`, `type`), so parents
come from an index and each parent's trace is pulled once.

Two parent indexes are used, covering complementary traffic:

- **token-transfer log** (`tokentx`) — for tokens; every internal
  `transfer`/`transferFrom` emits a Transfer event carrying its parent hash.
- **event log** (`getLogs`) — for everything else: a NON-token contract
  (oracle, registry, governance target) never appears in tokentx, but every
  state-changing call it receives tends to emit, and the log index carries the
  parent hash.

Parents in the window, minus known direct txns → pull each parent's raw trace
once → lift every **non-root** `call` entry targeting us → merge into the
stream ordered by (block, txIndex, trace position).

Two properties worth knowing:

- **Parents are successful by construction.** A reverted transaction emits no
  logs, so anything discovered through a Transfer event committed on-chain —
  which is what makes it sound to flatten one atomic transaction into several
  top-level calls. A sub-call that failed inside a successful parent
  (`try/catch`) still replays as an expected failure, since `hist_ok` comes
  from that trace entry's own error field.
- **Callers are NOT deployed.** An internal call is replayed as a direct call
  with the caller's address registry-mapped like any other sender. The thing
  under test is our contract's response to given inputs, and both legs get
  byte-identical calldata and the same `msg.sender` symbol. Contracts the
  target *calls out to* are different — see below.

**Dependency discovery.** Contracts our target calls are fetched, compiled and
deployed on both legs, so the call really happens (an inner txn on the AVM
side). Candidates come from three places, in confidence order:

1. **Observed callees** — `to` addresses of trace entries whose `from` is our
   contract. This is evidence the contract genuinely calls them, and it costs
   nothing extra for internal-call parents (same traces) plus a small sample of
   direct txns. Deliberately *not* "every address appearing in an argument":
   those are overwhelmingly transfer recipients, and fetching them would burn
   the rate limit on EOAs.
2. Constructor arguments that are verified contracts.
3. Hardcoded address literals in the source (the memecoin pattern: factory and
   router baked in, zero constructor args).

Verified ^0.8 dependencies, single-file or multi-file with source trees and
remappings, can be deployed directly. With
`--script-deps`, an observed runtime callee can instead become a stand-in even
when the main constructor has no dependencies (TokenMinter's USDC shape), with
historical return data served from a selector-aware tape on both legs. The AVM
leg additionally needs a directly deployed dependency to compile with puya-sol
(it reports and continues when it doesn't).

**A deployed dependency supplies code, not history.** This is the real boundary
of the closed-world filter: a *fresh* dependency holds none of the state years
of real transactions put there. Discovery converts skips into coverage only when the
dependency is effectively stateless (a library, a router, an oracle read) or
when its state is built by the same replayed window. A dependency whose state
predates the window cannot be recovered by deploying it.

### SP1 verifier cases

Tracked inputs for Succinct's SP1 stack on Ethereum: each case replays a
`SP1VerifierGateway` history with every routed `SP1Verifier` deployed as a
real dependency, so `verifyProof(bytes32,bytes,bytes)` crosses gateway ->
verifier (an inner app call on AVM; BN254 pairing via `ec_*` opcodes).

| case | gateway | verifiers (deps) | proofs |
|---|---|---|---|
| `zk_sp1_gateway` | Groth16 `0x397a5f7f…` | none (admin-only window) | none |
| `zk_sp1_groth16_joint` / `_controls` | Groth16 `0x397a5f7f…` | Groth16 v3.0.0, v4.0.0-rc.3, v5.0.0, v6.0.0, v6.1.0 | 24 real v6.1.0 (direct EOA calls) |
| `zk_sp1_plonk_joint` / `_controls` | PLONK `0x3b604117…` | PLONK v1.0.7/v1.0.8-testnet, v1.1.0, v1.2.0, v2.0.0, v3.0.0, v4.0.0-rc.3, v5.0.0, v6.0.0, v6.1.0, Groth16 v3.0.0 | 25 real v6.1.0 (Mantle OP Succinct consumers) |

- Admin ops after the gateways' ownership moved to the Safe `0xcafef00d…`
  are internal calls, lifted from the `RouteAdded`/`RouteFrozen` log parents
  (`fetch.py --internal`). For the PLONK gateway the direct txlist ends in
  2024, so its event-log window was widened by hand to the proof era.
- PLONK proofs only reach the gateway as consumer STATICCALLs, which
  `fetch.py` skips (views). They were lifted from the parents' raw traces
  (parents from `/api/v2/addresses/<gateway>/internal-transactions`) and are
  replayed as direct calls from the consumer's identity; `case.json`
  `lifted_view_calls` lists the parents.
- `_controls` cases append four synthetic calls after the last real proof
  (`case.json` `synthetic_controls`): changed public values, unknown verifier
  selector, truncated proof (all must revert) and the valid proof again.
- Expected closed-world skips: the PLONK gateway's route to
  `0x36b35377…` (unverified on Blockscout, so no local code) and the later
  freeze of that route. `zk_sp1_gateway` replays 1/26: its other calls need
  verifier deps it does not carry (use `zk_sp1_groth16_joint`).
- PLONK verifier programs are about 13 KB (under the 16 KiB cap); PLONK
  calldata is at most 1,732 B (964-byte proof).
- `sp1_three_contracts.py` (synthetic application -> gateway -> verifier) runs
  on avm-prover's oracle (`sp1_three_contracts.py evm|avm|diff`; not an `oracle_lane.sh` step). The lane deploys `--delegatable` programs as
  framework.deploy does (fresh creator, `__cp_$delegate` provisioned, creator
  rekeyed to the app), so `SP1Verifier` (it self-calls `this.Verify`) is
  created and its delegate copies run: 28 application calls, 25 successful on
  both legs, 0 findings (2026-10-17; needs avm-prover's mock ledger to treat a
  delete of an app created inside the folded group as a no-op).

## Scope & constraints

**Sources.** Verified solc ^0.8.x, single-file *or* multi-file (real file tree
+ the verification's own remappings). A contract's own verified settings
(viaIR + optimizer) are used as a **fallback** when a default oracle compile
fails — modern stack-heavy contracts (Permit2) don't compile without them, and
making it a fallback keeps the existing corpus on the exact oracle it was
validated against. Pre-0.8 sources may opt into `--relax-pre08`: both legs then
compile the identical ^0.8-relaxed source, preserving differential-oracle
validity while explicitly giving up bytecode fidelity and pre-0.8 unchecked-
arithmetic fidelity. Any resulting historical-status flips remain closed-world
skips and must be reported separately.

**Source and platform limits:**

- **Proxy execution.** Arbitrary delegatecall is unavailable, but this does
  not rule out replaying a proxy's implementation. `--source-from` and the
  explicit initializer/upgrade handling described above support direct
  implementation replay; `--delegatable` runs real proxies.
- **Vyper** (Curve, Yearn). Pre-0.8 Solidity is only source-differential via
  explicit pragma relaxation; it is not a byte-faithful replay of the deployed
  compiler's arithmetic semantics.
- **Unmodellable opcodes** — `codesize`, `extcodehash`/`.codehash` for a
  non-`this` address (its EVM value is a hash of EVM bytecode, meaningless
  across VMs), `tx.origin`. Known application identities can support AVM
  program inspection, but arbitrary EVM address/code introspection is not
  equivalent. See [the code-introspection policy](../../docs/src/content/docs/evm/inline-yul-boundary.md).
- **16 KiB program cap** (1 base + 7 extra pages × 2048 B under consensus
  v42). UniV4 PoolManager (26,721 B approval in `tests/sizes/chaindiff.txt`) exceeds it; programs are never split.
- **256 inner txns per top-level txn.** A Solidity loop of external calls
  (batch airdrop, multicall, liquidation sweep) has a ceiling the EVM lacks;
  verified on LocalNet at exactly 256 ok / 257 `too many inner transactions`.
  Classified as a platform limit so it can never masquerade as a finding.

**Replay-model limits:**

- **`msg.value` is replayed, SCALED identically on both legs** (default 1e12:
  1 ETH → 1 ALGO; `chd_common.VALUE_SCALE`, set 1 for a literal replay). A
  literal 1:1 is a supply impossibility, not a tuning choice: ETH carries 18
  decimals and ALGO 6, so the whole LocalNet supply (1.0e16 microAlgos) covers
  a handful of median ETH transfers.

  Applying the scale on BOTH legs is what keeps it sound. A *pass-through*
  contract behaves the same at any scale and replays for real; a
  *price-comparing* one (`require(msg.value >= price)`) sees a scaled
  msg.value against an unscaled price and reverts — **on both legs**, so the
  pair still agrees and the closed-world filter drops it. Scaling cannot
  manufacture a finding, only fail to gain coverage.

  Amounts exceeding uint64 after scaling are skipped as `value-too-wide`: an
  AVM amount field cannot express them.
- Outgoing external calls are not mocked; the closed-world filter skips any txn
  whose local result disagrees with its historical receipt, symmetrically.
- Constructors that call external contracts are only replayable when the
  dependency is itself verified and ^0.8 (single-file or multi-file) — otherwise the EVM
  *oracle* can't deploy either, and the case is skipped with that reason.
- Internal-call recovery needs a parent index: token-transfer logs, ordinary
  contract logs, or explicit parent-case hints. Eventless calls without a known
  parent remain outside discovery. Traces are rate-limited (paced with retries)
  and selected parent traces that can't be fetched are **reported**.
- The window is the FIRST N txns from creation (state must be built from
  genesis). Internal calls consume that budget, so the window gets denser but
  shorter — and a contract whose internal traffic starts later than its first N
  txns gains nothing without a deeper window.
- Reverted historical txns are replayed and must revert on both legs (status
  compared; revert payloads differ by VM and are not compared) — signal, not noise.
- **Block time is pinned on both legs.** Py-EVM's pending-header clock is
  pinned before backend construction. Creation and every call follow one
  shared, strictly increasing schedule on both legs: true historical
  timestamps on a freshly reset LocalNet, else one positive epoch shift.
  Historical gaps are preserved exactly; entries sharing a timestamp get
  deterministic one-second tie breaks (Py-EVM mines each entry in its own
  block). The differ has no timestamp tolerance.

  On the AVM side, `global LatestTimestamp` reports the **previous** block's
  timestamp (reaching an instant means sealing a block at it, then calling:
  one extra block per entry), and once a dev-mode timestamp offset is set the
  clock is **strictly monotonic** until algod restarts. So the clock is a
  **ratchet**: each replay advances it by its window's span, `algokit localnet
  reset` rewinds it to 0, and a clock more than 365 days ahead of wall time prints a warning (a
  far-future epoch can fail time-gated constructors). The shared base is
  re-derived per convergence attempt.

## Results

Per-case results are not kept in this README: a stale number reads exactly like
a verified one. Each `cases/<tag>/report.json` is that case's last run; re-run the cases you
want to quote and regenerate a table with `python3 results_table.py`. The tracked
check is the CI oracle lane (`ci_oracle_lane.py`).

## Known limits

- **16 KiB program cap**: larger programs such as UniV4 PoolManager (26,721 B in `tests/sizes/chaindiff.txt`)
  require source reduction/refactoring; programs are never split.
- **Raft protocol** (RToken, PositionManager, ERC20Indexable, 0.8.19): an
  earlier run failed compilation on vendored, unreachable OZ
  `Address.functionDelegateCall`; delegatecall diagnostics are now gated on
  reachability, and the replay needs a fresh run before claiming it passes.
- `wld`: constructor payload is 4276 B; one application argument holds at
  most 4096 B. Platform class (fix = bake ctor args into the program), counted.
- `blur`: 17-file multifile with `@openzeppelin` package imports; the EVM leg
  compiles it; an earlier AVM compile lacked the remapping, which the compile step now passes; it needs a fresh
  run.
- `susde`: its constructor exhausts the oracle's whole 12 M gas budget
  (`gasUsed=12000000`): an out-of-gas, not a missing dependency.
- `fbtc`, `gbp`: use `delegatecall` and fbtc also `try`/`catch`, in vendored
  libraries; replayable only with `--delegatable` or dead-path elimination
  ahead of the hard errors.

## Reading the report

`cases/<tag>/report.json` + console summary. Categories:
- `status_div` — one leg reverted, the other didn't (after closed-world
  filtering this is REAL signal).
- `value_div` — both succeeded, return values differ.
- `event_div` — emitted events differ (count, name, or args).
- `snapshot_div` — zero-arg getter state drifted between legs.
- `probe_div` — an ABI-driven parameterized view returned/reverted differently.
- `storage_div` / `storage_map_div` — state differs by Solidity variable name.
  Mapping divergences carry `last_write_txn`, the last txn that wrote that map,
  so the cause is localised instead of just "the end states differ".
- `storage_raw_div` — the raw word of a slot the EVM leg saw written but no typed path read differs from the AVM
  word at that slot (no box = zero, given a complete box read).
- `skips` — per-reason counts (value-too-wide / no-calldata / unknown-selector /
  decode-error / closed-world / avm-platform-limit).

### Noise classes (reported, not counted as findings)

Some values *must* differ between two local chains and would diverge for a
perfect compiler. These are classified, with the reason attached, rather than
whitelisted away wholesale:

- **chain id** — `DOMAIN_SEPARATOR()`, `chainId()`, and `eip712Domain()`, whose
  field 3 is the chain id (compared **masked**: the other six fields still have
  to match exactly, so a real divergence there is still reported).
- **block height** — `clock()` and height-parameterized getters (`getPastVotes`, `getPriorVotes`,
  `checkpoints`, …) always; a storage entry only when its delta matches the per-transaction EVM/AVM heights
  recorded by the replay.

Coverage warnings (⚠️) matter as much as divergences here: a comparison that
never happened reports as zero divergences, which looks exactly like a pass.

- `storage_maps_uncompared` — declared by the contract, not diffed.
- `storage_maps_unavailable` — EVM found mapping state, AVM found none.
- `storage_blind_slots` — slots the EVM leg *saw written* that no probe reads
  and whose raw word was not compared.
- `storage_boxes_unattributed` — boxes on chain that no derived key matched.
- `probe_platform_limits` — parameterized probes the AVM could not answer within its resource limits (not
  compared).

The warning payloads are grouped rather than sampled away: blind EVM slots are
grouped by physical class and writing signature, and unattributed AVM boxes by
name/value shape. Every unresolved slot identity is retained in the leg result.

## Storage tracing

There is no `debug_traceTransaction` on eth-tester, but the EVM runs
**in-process**, so every SSTORE funnels through `AccountDB.set_storage`;
patching that one method gives an exact per-txn written-slot set. Two things
fall out of it:

1. **Localisation**: a mapping divergence names the txn that last wrote it.
2. **Honest coverage**: every traced slot is checked against the slots the
   readers looked at; a slot written but never read is reported as blind
   rather than counted clean.

Both legs use one solc-`storageLayout` type walk that recursively follows
mapping values, structs, fixed/dynamic arrays, packed elements and structs
containing mappings. Keys come from typed calldata, sender/dependency
identities, bytes32 values returned by zero-argument getters, and values
discovered in storage (an `EnumerableSet` value array supplies the keys for its
position mapping). The AVM leg reads the reconstructed slot map with the same
walk, aligned with the ARC-56 of the artifact actually deployed, and also
enumerates the app's real boxes, reporting any that no derived key matched:
the only check that catches a **wrong key derivation** (both legs finding
nothing looks like an empty mapping). Parameterized view probes are
ABI-driven, final-state-only, and reuse typed values observed together in
replay calls.

Caveat, stated plainly: a write inside a frame that later reverts is journalled
away by py-evm but still appears in the trace, so the trace over-approximates.
That is the safe direction — it can over-state a blind spot, never hide one.
