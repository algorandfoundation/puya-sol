# Solidity semantic tests

The suite combines ported upstream Solidity semantic fixtures with puya-sol
regressions. Explicit Python assertions in `tests/<category>/test_*.py` are the
test oracle; Solidity `// ----` comments are not parsed at runtime.

Which contracts are copies of solc's tests, and their license: [NOTICE.md](NOTICE.md).

## Running

### Commands

Build the frontend and set up the pinned Puya environment as described in the
[build guide](../../docs/src/content/docs/getting-started/building.md). The test interpreter (Python 3.12) needs the
packages of [`tests/requirements.txt`](../requirements.txt): `python3 -m pip install -r tests/requirements.txt`
from the repository root. Runtime tests require
an already-running AlgoKit LocalNet with algod and KMD available, or another
dev-mode node selected with `PUYASOL_ALGOD_PORT` and `PUYASOL_KMD_PORT` (the
automatic LocalNet reset is then skipped).

From this directory:

```bash
# Every category (the full validation also runs ../solar; see docs/src/content/docs/contributing/testing.md).
PUYASOL_LOCALNET_RESET=0 pytest tests/ -q -n 2 --tb=short

# Focused compiler regressions.
PUYASOL_LOCALNET_RESET=0 pytest tests/puyasolRegression/test_builder_guards.py -q -n 2
PUYASOL_LOCALNET_RESET=0 pytest tests/puyasolRegression/test_native_payments.py -q -n 2
PUYASOL_LOCALNET_RESET=0 pytest tests/smoke/ -q

# Harness units; no node needed.
pytest framework -q
```

Always set `PUYASOL_LOCALNET_RESET=0` when preserving the current ledger matters.
Without it, the collection hook can automatically reset an aged LocalNet for a
large run, deleting its apps and state. Do not rebuild or replace the compiler
or backend while a suite is running.

### Mode lanes

`PUYA_SOL_EXTRA_ARGS` appends compiler flags to every compile, for example an
EVM-profile lane: `PUYA_SOL_EXTRA_ARGS="--contract-abi evm" pytest tests/ -q -n 2`.
A test that pins a different value of the same scalar option (`--contract-abi`,
`--codegen`) is skipped with the conflict as its reason, so a lane's pass count
covers only tests that ran in that mode.

### Compiler and caches

The harness defaults to `build/puya-sol` and `puya/.venv/bin/puya`; select
alternate builds with `PUYA_SOL_COMPILER` and `PUYA_SOL_PUYA` (see
[framework/paths.py](framework/paths.py)). Unlike an ordinary compiler
invocation, every compile passes `--allow-divergence` for the documented AVM
adaptations (`_RESEARCH_DIVERGENCES` in [framework/compile.py](framework/compile.py)).

Compile caches live in `.compile_cache/` (`PUYA_SOL_CACHE_DIR` gives a
concurrent run its own), with per-test artifacts under `out/`. The cache key
covers the compiler binary, the staged standard library, the installed backend
packages and every imported source, so a rebuild or edit misses on its own;
there is no need to clear it. Entries are grouped by compiler build under `l1/`, and a test session starts by
deleting the groups of other builds, which can never hit again (`PUYA_SOL_CACHE_KEEP_STALE=1` keeps them); the
AWST-keyed `backend/` layer stays. `PUYASOL_VERIFY_PROGRAM_BIN=1` checks every reused
program against algod's assembler.
These generated directories are ignored; the harness mirrors current artifacts
for diagnostics and tests that inspect compiler output, except the AWST, which is
neither mirrored nor cached: a test that reads it calls `harness.awst()`. Keep generated reports,
logs and per-run summaries out of the repository. Intentional source fixtures
and the maintained size tables remain tracked.

## Adding tests

Place fixtures under `tests/<category>/contracts/` and add explicit assertions
in that category's Python module. Relative fixture paths are resolved against
`tests/`, so include the `contracts/` component:

```python
def test_basic(harness):
    app = harness.compile_and_deploy("smoke/contracts/basic.sol")
    result = harness.call(app, "f(uint256)", 3)
    assert tuple(result.abi_return) == (3, 3)
```

An expected value is what solc 0.8.39 gives on an EVM for the same call, measured, not worked out by hand.

Use `contract_name=` for a particular contract, `ctor_args=` for constructor
arguments, and `extra_args=` for compiler options. `harness.call_raw` exercises
raw selectors; `harness.call_bare` exercises receive/fallback routing. A call
that reverts raises `UnexpectedRevert`, so a plain call asserts success. A call
expected to fail is only simulated, and `expect_revert=` names what it must fail
on (`framework.revert`):

- `Panic(0x11)`: a check of that Solidity panic (its message says which:
  `PANIC_CHECKS`), or the AVM trap that implements it;
- `ErrorString("msg")`: `Error(string)` revert data, as solc encodes it;
- `Check("not payable")`: the assert with that message, one of puya-sol's own
  checks or a custom error (its assert carries the error's name);
- `RawRevert(b"")`: a failure of the program with no data and no named check
  (`revert()`, `require(c)`); `RawRevert(data)` exactly that revert data;
- `Trap("invalid applicationargs index 0")`: an AVM opcode failure.

The harness finds the failing assert's message through the program's ARC-56
`sourceInfo` (`Result.failed_check`), also for a program it did not deploy (a
contract's child, a delegate copy), and takes the revert data from the
transaction that failed. A call that succeeds raises `UnexpectedSuccess`; one
that fails on anything else raises `WrongFailure` and says what it failed on.
A test about a platform limit names it, `expect_revert="self-call"` (the names
are `framework.avm_errors.PLATFORM_CLASSES`); a tuple accepts any of its
entries. `expect_revert=True` accepts any failure of the program: it is left
only in expected-failure tests. Pass `allow_revert=True` to submit a call that
may revert and inspect `result` yourself (`Check("...").accepts(result)`).
`PUYASOL_RECORD_REVERTS=<file>` writes one JSON line per expected failure: what
stopped it, where. Keep compiler/backend defects distinct from
documented platform divergences; do not weaken an assertion or add an xfail
solely to make a run green. See [the smoke tests](tests/smoke/test_smoke.py)
and [the harness API](framework/harness.py) for working examples.
