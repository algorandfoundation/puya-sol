---
title: "Chainwide replays"
description: "Differential replays of deployed EVM systems' mainnet history against puya-sol builds on the AVM: the method, the lanes this repository runs, their commands and recorded results."
---

A chainwide differential replay takes the real transaction history of a deployed, verified Solidity system and runs
it on two legs:

- an **EVM leg**: py-evm running the verified sources (or the mainnet bytecode) at their historical addresses;
- an **AVM leg**: the same source compiled with puya-sol, deployed on a private dev-mode algod (LocalNet) or on
  avm-prover's oracle (go-algorand's evaluator over an in-memory ledger).

Each replay unit (a "root": an outermost call into the system, from a top-level transaction or recovered from a call
trace) is compared on status, return data and events. Some lanes also compare storage slots or final-state getters.
Mainnet's own outcome is used as a check of the EVM leg.

This page describes the replays this repository holds and runs, in
[`tests/chainwide-historical-diff/`](https://github.com/algorandfoundation/puya-sol/blob/main/tests/chainwide-historical-diff/README.md):
the per-contract replayer (on LocalNet or on avm-prover's oracle), the oracle-backed joint lanes (CCTP, a Uniswap V2
slice, ConditionalTokens, CTFExchange), the CI oracle lane, and `protocols/*/builds.json`, the compile inputs that the
`chaindiff` size table measures. Replays of complete protocol histories were also run with harnesses kept outside this
repository; their results are not reproduced here.

## Pipeline

```mermaid
flowchart LR
  census["Census<br/>logs, trace_filter, explorer txlists"] --> roots["Roots<br/>outermost calls, mainnet order"]
  src["Verified sources"] --> prep["Prepare / port<br/>pragmas, stand-ins, AVM-only patches"]
  prep --> evmb["solc build"]
  prep --> avmb["puya-sol build"]
  roots --> evm["EVM leg<br/>py-evm"]
  roots --> avm["AVM leg<br/>dev-mode algod or oracle"]
  evmb --> evm
  avmb --> avm
  evm --> diff["Diff per root<br/>status, return data, events"]
  avm --> diff
  main["Mainnet receipts"] -. fidelity .-> evm
  diff --> cats["Categories<br/>match, both revert, platform limit, divergence"]
```

Outside contracts (tokens, oracles, routers, integrators) are replaced by stand-ins on both legs: `StandInERC20`,
`ReplayRouter`, or the `Recorded` stand-in that answers from the EVM leg's recorded calls (Folks, Morpho). Sender
addresses, app identities and value units are translated identically on both legs.

## What counts as a divergence

A root is a **match** when status, return data and every event agree, and **both revert** when both legs reject it.
Anything else is examined before it is called a divergence:

- **Platform limit.** An AVM-only failure that the AVM cannot run as the EVM does (argument size, log size, opcode
  budget, call depth, references, `try`/`catch` of a failing inner call, native value units; see
  [costs and limits](../reference/costs-and-limits.md)). These are reported apart from findings.
- **Skips.** To keep the two states in lockstep after a platform limit, a lane can skip that root on both legs.
- **Knock-on.** A root that fails only because an earlier platform-limited root changed the state.
- **Closed-world filter.** In the per-contract lane, a transaction whose local EVM status disagrees with its
  historical receipt touched state outside the replay and is skipped symmetrically on both legs.
- **Harness artifacts and noise classes.** Values that must differ between two chains (chain id, block height) are
  classified noise in the per-contract differ.

What remains is a divergence. The per-contract differ's categories are `status_div`, `value_div`, `event_div`,
`snapshot_div`, `probe_div` and `storage_div` / `storage_map_div`, with coverage warnings (blind slots, uncompared
maps, unattributed boxes) reported because "a comparison that never happened reports as zero divergences".

## Running

### In-repo lanes

From `tests/chainwide-historical-diff/` (see its
[README](https://github.com/algorandfoundation/puya-sol/blob/main/tests/chainwide-historical-diff/README.md)):

```bash
# all oracle-backed replays on the current build/puya-sol, one process at a time
bash oracle_lane.sh [tag] [cases children cctp1 cctp2 univ2]

# per-contract replay on avm-prover's oracle, then the differ
python3 oracle_case.py cases/vanry && python3 differ.py cases/vanry

# per-contract replay on LocalNet: fetch (cached) + replay + diff
python3 replay.py pepe --host eth.blockscout.com \
    --address 0x6982508145454Ce325dDbE47a25d4ec3d2311933 --max-txns 300

# CI entry point over the tracked cases (selftest, vanry, eul, pol)
python3 ci_oracle_lane.py
```

`oracle_lane.sh` writes `$LANE_OUT/status-oracle-<tag>.txt` (default `LANE_OUT=/tmp/oracle-lane`); the oracle binary
is found through `AVM_PROVER_ROOT`. Unit tests (no network, no prover), from the repository root:

```bash
python3 -m pytest -q tests/chainwide-historical-diff/test_*.py
```

The LocalNet lane ratchets the dev-mode clock forward; the README asks for a disposable LocalNet, never a shared one.

Program sizes of the protocol builds (compiled unsplit from `protocols/*/builds.json`) are tracked in
[`tests/sizes/chaindiff.txt`](https://github.com/algorandfoundation/puya-sol/blob/main/tests/sizes/chaindiff.txt), and
of the per-contract cases in
[`tests/sizes/chainwide.txt`](https://github.com/algorandfoundation/puya-sol/blob/main/tests/sizes/chainwide.txt):

```bash
python3 tests/sizes/sizes.py --corpus chaindiff --write
python3 tests/sizes/sizes.py --corpus chainwide --write
```

## Results: in-repo oracle lanes

Outcomes as recorded in
[`tests/chainwide-historical-diff/README.md`](https://github.com/algorandfoundation/puya-sol/blob/main/tests/chainwide-historical-diff/README.md).

| Lane | Replayed | Outcome |
|---|---|---|
| CCTP v1 joint (`cctp1`) | First 300 roots (266 `receiveMessage`, 8 `depositForBurn`, 2 `replaceDepositForBurn`) | 300/300 statuses, events identical in 299 transactions, 283 slots identical + 5 after address folding, 0 findings |
| CCTP v2 joint (`cctp2`) | First 300 roots | 300/300 statuses, events identical in 300 transactions, 31 slots identical + 4 folded, 0 findings |
| Uniswap V2 slice (`univ2/`) | 1,117 roots (to the 300th EOA root, block 10,091,969; 82 pairs) | 967 match, 150 revert on both legs, 0 findings |
| Uniswap V2 flash swap (`univ2/fixture_flash/`) | 6 roots | 6 match, 0 findings; mainnet check 4 roots x 2 legs, 0 mismatches |
| SP1 three contracts (`sp1_three_contracts.py`) | Synthetic application, gateway, verifier | 28 application calls, 25 successful on both legs, 0 findings |
| `cd_pm_ctf` per-contract case | 33 direct `prepareCondition` calls, 534 probes | 0 divergences |
| Per-contract cases (`selftest`, `pol`, `eul`, `vanry`, others) | CI floors: selftest 17, pol 21, vanry 9, eul 245 replayed transactions (`ci_oracle_lane.py`) | not recorded: each `cases/<tag>/report.json` is the last local run and is not tracked; the README regenerates tables with `results_table.py` |

The README also records runs of the ConditionalTokens (`pmctf/`) and CTFExchange (`pmexch/`) lanes made on builds
that were not committed; run those lanes with the commands above for a result on the current build.

## Program sizes

`tests/sizes/chaindiff.txt` compiles the protocol builds unsplit: the contracts each build's main file declares and
what they create or link. These programs in it are over the 16,384-byte cap, so they cannot be deployed as one
application:

| Project | Rows | Over 16 KiB |
|---|---|---|
| aave-v4 | 24 | HubInstance, SpokeInstance (and its `__runtime` program) |
| ccip | 45 | FeeQuoter, OffRamp, OnRamp (and their `__runtime` programs), the `__runtime` program of SiloedLockReleaseTokenPool |
| cctp | 17 | none |
| folks-xchain | 42 | HubCircleTokenPool and HubNonBridgedTokenPool (and their `__runtime` programs), the `__runtime` program of LoanManager |
| polymarket-v1 | 6 | none |
| polymarket-v2 | 8 | CTFExchange (both the CTFExchange and NegRiskCtfExchange builds) |
| uniswap-v2 | 7 | none |
| uniswap-v3 | 11 | NonfungiblePositionManager and SwapRouter02 (and their `__runtime` programs), UniswapV3Pool |
| uniswap-v4 | 13 | PoolManager, PositionManager, UniversalRouter (and their `__runtime` programs) |

`tests/sizes/chainwide.txt` has no program over 16 KiB.

## Limits the replays meet

Roots that a lane reports as platform limits hit the AVM limits that [costs and limits](../reference/costs-and-limits.md)
describes: the 16 KiB program size, 4,096 bytes per application argument, 1,024 bytes of logs per call, the opcode
budget, 8 levels of nested calls, 256 inner transactions per group, re-entry (an application already in the call chain
cannot be called again), and a failed inner call that `try`/`catch` cannot catch. Besides these:

- **Native value units.** ETH has 18 decimals and Algo 6: a lane scales values (by 10^12 by default) on both legs and
  skips amounts over a `uint64` after scaling.
- **Refused cases.** The oracle lane refuses, rather than approximates, linked libraries and unresolved deployment
  templates, dependencies whose constructors create applications, box-provisioned grandchildren, non-default routes,
  and events of reused delegate copies.
- **Clock.** The dev-mode clock only moves forward: once its offset is set, timestamps increase strictly until algod
  restarts, and a restarted algod forgets the offset. Use a disposable LocalNet for the LocalNet lane.
