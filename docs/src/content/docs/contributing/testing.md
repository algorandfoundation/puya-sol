---
title: "Testing"
description: "The test suites, what they need, the full validation run, and the size and opcode-cost tables."
---

The Solidity semantic-test corpus, imported from
`solidity/test/libsolidity/semanticTests/` and extended with local regressions,
drives most of the coverage. This research harness explicitly opts into
every AVM adaptation that is otherwise a compile error, so it can measure
and classify those differences; ordinary compiler invocations preserve source
text and apply the [fidelity policy](../evm/compiler-enforcement.md). The
[test guide](https://github.com/algorandfoundation/puya-sol/blob/main/tests/solidity-semantic-tests/README.md) describes harness setup
and validation commands. Keep generated reports out of the repository.

## What the tests need

Besides a [built compiler and the Puya environment](../getting-started/building.md):

- **Python 3.12 with the test packages**: `python3 -m pip install -r tests/requirements.txt` (pytest, pytest-xdist,
  algokit-utils, py-algorand-sdk and the hashing and ABI packages the tests import, at the versions the suites are
  validated with).
- **A node, for the tests that deploy and call**: Docker and [AlgoKit](https://github.com/algorandfoundation/algokit-cli)
  (`pipx install algokit`, then `algokit localnet start`), or another dev-mode node named with `PUYASOL_ALGOD_PORT`
  and `PUYASOL_KMD_PORT`. The unit tests, the syntax corpus and the size tables need none.
- **For the EVM side of the replay tools**, an environment of its own
  ([setup](https://github.com/algorandfoundation/puya-sol/tree/main/tests/chainwide-historical-diff#setup)).
- **Disk.** The suite keeps a compile cache under `tests/solidity-semantic-tests/.compile_cache/` and the size tables
  one under `build/sizes/`: 5.7 GB and 1.6 GB after the full validation here.

Run the full suite (requires AlgoKit LocalNet running):

```bash
cd tests/solidity-semantic-tests
PUYASOL_LOCALNET_RESET=0 pytest tests/ -n 2     # all categories
PUYASOL_LOCALNET_RESET=0 pytest tests/conversions/ -q
PUYASOL_LOCALNET_RESET=0 pytest tests/puyasolRegression/test_builder_guards.py -q -n 2
```

`PUYASOL_LOCALNET_RESET=0` preserves the existing LocalNet ledger during tests.
`PUYASOL_ALGOD_PORT` and `PUYASOL_KMD_PORT` point the harness at another dev-mode
node instead of LocalNet. The harness connects to the node when a test first deploys
or calls: a test that only compiles runs without one.

A contract that calls itself compiles only with `--self-calls`. The harness passes the option for the sources listed
in `tests/self-calls.txt` (paths relative to `tests/`) and for no other, and the size tables read the same list. A new
fixture that calls itself fails with the compiler's error until it is listed; an entry whose compile builds no
contract with delegate copies is refused. A test that compiles a source it writes itself passes the option in
`extra_args`.

A compile's programs, ARC-56 files and log are copied to the test's output folder; its AWST is not, and is not kept
in the compile cache either (it is about nine tenths of a compile's bytes). A test that inspects the AWST asks for
it: `harness.awst()` for the harness's last compile, `framework.compile.awst_roots(artifacts)` for a compile made
with `compile_sol`. The sources of a multi-source fixture are written to a folder named after their content, so the
same fixture compiles from the same paths on every run.

## Full validation

A change is validated by all of the following, run locally from the repository root. This repository has no CI workflow,
so nothing runs on a push.

```bash
git diff --check "$(git hash-object -t tree /dev/null)"   # whitespace errors in tracked files (.gitattributes)
ctest --test-dir build                                    # C++ and driver tests
(cd tests/solidity-semantic-tests && pytest framework -q) # harness units (no node)
(cd tests/chainwide-historical-diff && pytest -q test_*.py)  # replayer units (no node)
python3 -m unittest discover -s tests/sizes -q            # size and cost tool units (no node)
pytest tests/syntax-corpus -n 2 -q                        # solc's syntax tests, frontend only (no node)
for c in regression chainwide chaindiff avm-stdlib; do    # the four size tables, after refreshing them (below)
  python3 tests/sizes/sizes.py --corpus $c --check
done
python3 tests/solar/safe-solady/compare.py --check        # Solady's upstream and assembly-free sizes
(cd tests/chainwide-historical-diff                       # the two oracle steps, started beside the suite:
 python3 ci_oracle_lane.py                                #   tracked cases on avm-prover's oracle
 bash oracle_lane.sh) > /tmp/oracle-steps.log 2>&1 &      #   cases, children, CCTP v1 and v2, Uniswap V2
cd tests/solidity-semantic-tests
PUYASOL_LOCALNET_RESET=0 pytest tests/ ../solar ../avm-stdlib -n 2  # the suite, the Solar-derived tests and
                                                          #   the AVM.sol tests (needs a node)
cd ../..
pytest tests/delegatecall -q                              # delegatecall emulation (needs a node)
wait                                                      # the oracle steps: read /tmp/oracle-steps.log
cd docs && npm run build                                  # the site: internal links checked, docs/llms rewritten
```

The steps that need no node come first: the C++ tests, the three sets of unit tests and the syntax corpus take about
a minute together and fail before the long steps start. The replayer units that run the EVM side need its Python
environment, and two read cached CCTP histories; where either is absent they are skipped with what they need, so a
validation has both and reports no skip there (setup:
[the chainwide README](https://github.com/algorandfoundation/puya-sol/tree/main/tests/chainwide-historical-diff#setup)).
The whitespace check compares the empty tree with the
working tree, so it sees uncommitted changes; the sources of deployed contracts copied under
`tests/chainwide-historical-diff/` are kept as published and skipped.

The syntax corpus runs the frontend on solc's syntax tests, single-source and multi-source: 3,530 of the 3,553
files, the others being those solc only parses, those that need its experimental mode and those whose `EVMVersion`
setting allows no version outside it. Each is compiled without its expectations and at an EVM version its
`EVMVersion` setting allows (the default, `osaka`, when it can).

- A file that solc accepts (1,264) either compiles or is refused with the first error line recorded for it in
  `tests/syntax-corpus/refusals.txt` (202 files: 121 declare no contract to build, 27 have a contract that calls
  itself, which the corpus compiles without `--self-calls`, and the others meet a documented refusal).
- A file in which solc reports errors (2,266) fails with the same error ids, each as often as in the file's
  expectations, or does what `tests/syntax-corpus/error-differences.txt` records for it (26 files: 17 use
  fixed-point types, which the compiler refuses itself; 7 have an error that solc raises only when it generates
  code or with the Yul optimizer on, so 6 of them compile and one reports its other errors; in 2 solc reports an
  error twice at one place and the frontend prints it once).

No recorded outcome may be an internal compiler error. A change that makes a file do something else shows as a
failing case; record the new state with `python3 tests/syntax-corpus/test_syntax_corpus.py --write` and review the
diff of the two tables.

The two oracle steps need the avm-prover oracle binary, found through `AVM_PROVER_ROOT`;
[chainwide replays](chainwide-replays.md) says what each lane covers. They use no node and one process, so they
run beside the suite and add nothing to its time: on six cores the suite at two workers took 38 minutes with
them beside it and the same alone, where the steps after it added 29. Each replay keeps one oracle process for
its whole run when the oracle serves (`avmoracle --serve`; its `--build-info` reports `serve`), and starts one per
request otherwise: `oracle_lane.sh` alone took 24 minutes with a process per request and 7 with a serving one. Do
not rebuild the compiler while any of these runs.

`oracle_lane.sh` also measures what the programs cost to run: every replayed call's opcode cost goes to
`$LANE_OUT/costs-<tag>.txt`, checked against the committed table `tests/sizes/opcode-costs.txt` (the `costs:` line
of the step's status file; see [executed opcode costs](#executed-opcode-costs)).

### The by-reference run

By default the compiler holds a memory object as a stack value while its analysis shows that the object has one
owner ([memory model](../internals/memory-model.md)). `--no-memory-promotion` holds every memory object in
the modelled memory, as solc does, so no result of a build with it depends on the analysis.

A change is validated on the default build. The by-reference build is not part of every validation: run it
when a change touches the memory analysis or the lowering of an object held by reference. It is meant for an
exhaustive job that runs on its own schedule.

```bash
(cd tests/chainwide-historical-diff
 PUYA_SOL_EXTRA_ARGS=--no-memory-promotion python3 ci_oracle_lane.py
 PUYA_SOL_EXTRA_ARGS=--no-memory-promotion bash oracle_lane.sh) > /tmp/oracle-steps-by-reference.log 2>&1 &
cd tests/solidity-semantic-tests
PUYASOL_LOCALNET_RESET=0 PUYA_SOL_EXTRA_ARGS=--no-memory-promotion pytest tests/ ../solar -n 2
wait
```

Start it after the default run's oracle steps have ended: both write the same case folders.
`PUYA_SOL_EXTRA_ARGS` reaches every compile of the suite and of the two oracle steps. The suite's outcome has to
equal the default run's: a test that passes in one and fails in the other is a defect, in the analysis when the
default run is the wrong one and in the by-reference lowering otherwise. The replays compare the by-reference
build with the EVM directly; each step prints the size of every program it deploys, and a size that differs
from the default run's shows that the flag was in effect.

A test that is about promotion itself, or that needs the size or opcode budget of the promoted program, carries
`@pytest.mark.needs_promotion("<reason>")` and is skipped in this run. The marker is not for a test that fails by
reference for a reason nobody has looked at: that one stays failing.

### The creation and runtime run

`--creation-runtime-separation` builds a contract with a deferred constructor as a creation program and a runtime
program ([options](../reference/options.md)). The suite runs with it the same way:

```bash
cd tests/solidity-semantic-tests
PUYASOL_LOCALNET_RESET=0 PUYA_SOL_EXTRA_ARGS=--creation-runtime-separation pytest tests/ ../solar -n 2
```

The harness deploys every contract the compiler built as a pair through the pair: it reads from the outputs that
the deferred-constructor routes are `UpdateApplication` calls (the ARC-56 under the ARC-4 profile, the lifecycle
routes of `artifact-manifest.json` under the EVM profile). The outcome has to equal the default run's. Run it when
a change touches the roles of a program, the lifecycle routes or what a program does when a call ends.

The oracle steps take the same variable (`PUYA_SOL_EXTRA_ARGS=--creation-runtime-separation python3
ci_oracle_lane.py`, and so for `oracle_lane.sh`). Their tools deploy a pair as the harness does: `__postInit` is an
`UpdateApplication` call that carries the runtime program, which the replay runs from then on. That needs an oracle
build whose requests can carry the programs an update installs (`update_approval_program`,
`update_clear_state_program`); with an older build `__postInit` fails. The cost table then differs from the
committed one: compare it with `costs.py --compare`, which prints for each lane the total before and after, how
many calls cost more and how many less, and the call with the largest change each way.

A test that is about the one program of such a contract (it ends the construction with a plain call, reads that
program, or compares it with the pair) carries `@pytest.mark.one_program("<reason>")` and is skipped in this run.

## Bytecode sizes

The committed tables under `tests/sizes/` record assembled approval/clear bytes
and static TEAL instruction counts. They cover the regression contracts, the
tracked chainwide replay inputs, the AVM standard-library fixtures and the
protocol builds under
[`tests/chainwide-historical-diff/protocols/`](https://github.com/algorandfoundation/puya-sol/tree/main/tests/chainwide-historical-diff/protocols).
Static instruction counts are not executed opcode cost ([executed opcode costs](#executed-opcode-costs) has
those). Refresh these tables
alongside compiler changes so the commit diff shows each program's growth or
reduction; `sizes.py --corpus <name> --check` verifies that corpus's table against the current build. There is no
expensive automatic Git hook.
`ERR`/`EMPTY` rows record outcomes under these fixed profiles, including negative
and profile-specific fixtures; this census is not the semantic test score.

```bash
cmake --build build --parallel 2
python3 tests/sizes/sizes.py --write
python3 tests/sizes/sizes.py --corpus chainwide --write
python3 tests/sizes/sizes.py --corpus avm-stdlib --write
python3 tests/sizes/sizes.py --corpus chaindiff --write
python3 tests/sizes/sizes.py --check                      # one corpus per run; regression unless --corpus names another
python3 tests/sizes/diff_commits.py --base HEAD~1 --json /tmp/size-delta.json
python3 tests/sizes/diff_commits.py --base <rev> --corpus chainwide --teal-diffs /tmp/teal
```

The compiler must match its binary/source/standard-library build manifest.
Cache keys include source and import contents, flags, the actual backend and
compiler, and the measurement code. Only programs compiling on both sides
contribute to size deltas; failures, recoveries and added/removed programs are
reported separately. Historical comparisons hold the current corpus and chosen
Puya backend fixed, even if the old commit pinned a different backend.

Raw compile output is temporary; only explicitly requested TEAL diffs are retained.
`build/sizes/` keeps at most eight small census records and two
historical compiler snapshots; historical worktrees are removed after building.
It also keeps Puya's output per unit, keyed by the AWST, the options and the Puya that ran: a compiler change that
leaves a unit's AWST alone skips Puya for it, and the driver's own step after Puya (`--finish-backend`) runs again
on what is restored, so a change to that step needs no cold run either.
An interrupted historical build must be recovered before another is allocated.
Runs refuse to overlap an active semantic suite or another size run.
Use `--corpus chainwide-local --only <tag> --out /tmp/sizes.txt` for downloaded
cases; these inputs are not a reproducible CI corpus and cannot overwrite a
canonical table. No size increase is automatically forbidden: an intentional
increase must be visible in the updated table and reviewed with its reason.
`--write` refuses to record a source that compiled before and fails now unless
`--accept-regressions` is given.

## Executed opcode costs

The size tables count bytes and static instructions; what a call costs to run is in `tests/sizes/opcode-costs.txt`.
It has one row per replayed call of the `oracle_lane.sh` steps: the per-contract cases with their deployment, the
child and proxy runs, CCTP v1 and v2, and Uniswap V2 with its flash-swap fixture. A row gives the lane, the call,
its result and the opcodes the compiled programs executed in it, as go-algorand counts them per program; the
lanes' own forwarding and budget-helper programs are left out, and `deploy` is the whole deployment. The costs come
from avm-prover's oracle, which reports each application's cost (`app_costs`); with an oracle that does not, an
accepted call has no cost and the step records none for that lane. `AVM_ORACLE_BIN` names the oracle binary
(default: `<AVM_PROVER_ROOT>/oracle/avmoracle`).

AVM execution is deterministic: for one compiler and one set of inputs every row is the same in every run, so a
changed row is the compiler's doing. Refresh the table with the size tables:

```bash
(cd tests/chainwide-historical-diff && LANE_OUT=/tmp/oracle-lane bash oracle_lane.sh run)
python3 tests/sizes/costs.py --check /tmp/oracle-lane/costs-run.txt   # also the costs: line of the status file, before ORACLE DONE
python3 tests/sizes/costs.py --write /tmp/oracle-lane/costs-run.txt
python3 tests/sizes/costs.py --compare <old> <new>                   # per lane: totals, costlier and cheaper calls
```

Size and cost are reported apart, and a change's review reads both: a program can grow and run cheaper (a body
written out at one call site) or shrink and run dearer (one body shared by several calls).

## Checking a memory or storage change

- Frontend corpus: compile every suite source with the previous and the new
  binary and compare hashed AWST and exit codes. Refactors must be
  byte-identical; behavior changes list the sources they touch.
- Memory identity probes:
  `tests/solidity-semantic-tests/tests/puyasolRegression/test_memory_identity.py`
  (alias then rebind, `f(a, a)`, mutation through a call, struct alias,
  returned reference, storage and ABI copies, shared child, fixed narrow
  arrays, named returns, reference-slot reassignment, string member, unique
  beside shared, fresh binding, alias via return).
- Page boundaries: `test_memory_page_rounding.py` and the shared word-helper
  probe `test_memory_word_helpers.py` in the same directory.
- Sizes: compile the affected units directly with both binaries (the
  `sizes.py --check` log does not attribute a delta to a change), then refresh
  the full tables. Any change to memory geometry needs broad size measurements.
- Chainwide oracle lane (`tests/chainwide-historical-diff/ci_oracle_lane.py`)
  and the LocalNet replay for cases whose memory or storage shapes changed.
