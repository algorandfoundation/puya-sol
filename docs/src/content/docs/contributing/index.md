---
title: "Contributing"
description: "How to make a change to puya-sol: setup, the change loop, conventions and what a pull request needs."
---

## Before you start

- Build the compiler and run [your first contract](../getting-started/first-contract.md); keep that loop working while
  you change things.
- Read the [architecture](../internals/architecture.md) and the internals page for the area you touch
  ([memory](../internals/memory-model.md), [storage](../internals/storage-format.md),
  [calls](../internals/calls-and-delegation.md)).
- A behaviour that differs from the EVM is either a documented [EVM divergence](../evm/index.md) (policy) or a bug.
  Check the divergence pages before treating a difference as a bug.

## The change loop

```mermaid
flowchart LR
    repro["reproduce<br/>(a failing test)"] --> fix["change the builder"]
    fix --> build["cmake --build build"]
    build --> focused["focused tests"]
    focused --> sizes["size tables"]
    sizes --> suite["full suite"]
    suite --> docs["docs"]
```

1. **Reproduce first.** Write the regression test before the fix, under
   `tests/solidity-semantic-tests/tests/puyasolRegression/` (a contract in `contracts/` plus a `test_*.py`), and check
   it fails on the current compiler. Expected values come from solc and an EVM, not from what the compiler happens to
   produce: compute them with solc on an EVM (legacy and via-IR when they can differ).
2. **Change the builder** (`src/builder/`). Rebuild with `cmake --build build -j<N>` (it also writes the build
   manifest). The build compiles the compiler's own sources with
   `-Wall -Wextra` (solc's and Boost's headers are system headers): leave no new warning.
3. **Run the focused tests**, then the C++ tests (`ctest --test-dir build`).
4. **Measure sizes.** Regenerate the four [size tables](testing.md#bytecode-sizes) and compare them with the committed
   ones. A refactor must leave every program byte-identical; a size change is reported per table.
5. **Run the full validation** ([testing](testing.md#full-validation)): the suite on a LocalNet or another dev-mode
   node, the harness and replayer units, and the chainwide oracle lanes.
6. **Update the docs** in `docs/src/content/docs/` when behaviour, flags or limits change, and check them with
   `cd docs && npm run build` (it validates every internal link).

## Conventions

- **solc decides; the builder lowers.** Names, types, inheritance, call graphs and Yul analysis come from solc's
  annotations, never from re-parsing or re-deriving them.
- **No silent approximation.** Behaviour the AVM cannot reproduce exactly is a compile error, or an explicit
  `--allow-divergence <name>` in `src/builder/avm/EvmFeaturePolicy.cpp` and a page under `evm/`. A wrong value is
  never an acceptable fallback.
- **Explicit flags, not fingerprints.** Behaviour never changes because of what a source looks like (its name, a hash,
  a recognized library); it changes through a named compiler option.
- **Improvements apply to every program.** A size or speed change that helps one contract's shape at others' expense
  does not go in.
- **One class per language construct** in `src/builder/ast/`; helpers stay with the code that uses them.
- **One folder per subsystem, includes point down.** `src/README.md` describes the top-level folders and lists the
  folders of `src/builder/` from the lowest to the highest; each folder of `src/builder/` has a short `README.md`. A file includes its own folder and the lower folders (those
  listed before it in `src/README.md`), never a higher one; `ctest` fails on an include of a higher folder
  (`tests/cmake/IncludeDirectionTest.cmake`). A header is in the lowest folder
  that uses its declarations; a definition that needs a higher folder is in a `.cpp` of that folder. Each
  top-level folder is one namespace: `puyasol::driver`, `puyasol::awst`, `puyasol::builder`.
- **Open bugs stay visible.** A known miscompilation is a failing test, not an `xfail`; `xfail` is for documented
  divergences.
- **Comments are terse** and say why, not what.

## Pull requests

- One topic per pull request; refactors separate from behaviour changes.
- The description states what changed and why, the tests added (and that they failed before), and the size deltas
  against the committed tables for all four corpora.
- The size tables, tests and docs ship in the same pull request as the change.

## Reporting

- Bugs: open an issue with the smallest Solidity source that shows it, the command line, and the expected (EVM) and
  actual results.
- Security problems: do not open a public issue; follow the [security policy](security.md).
