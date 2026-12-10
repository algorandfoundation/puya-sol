---
title: "CLI reference"
description: "Every puya-sol command-line option, grouped by purpose."
---

```bash
build/puya-sol --source <file> [--source <file> ...] --puya-path <puya> [options]
```

`puya-sol --help` prints the same list. Options that take a value are written `--name <value>`; "repeatable" options
can be given more than once.

Each option is explained in full in [compiler options in depth](options.md).

## Input and output

| Option | Meaning |
|---|---|
| `--source <file>` | A Solidity source file. Required; repeatable. The contracts these files declare are built; those of imported files only when a built program creates or links them. |
| `--import-path <path>` | A root for resolving imports. Repeatable. Pass the source root so explicit files and imports resolve to the same source units. |
| `--remapping <prefix=target>` | An import remapping, as in solc. Repeatable. |
| `--output-dir <dir>` | Where artifacts go (default `out`). |
| `--puya-path <path>` | The Puya backend executable (`puya/.venv/bin/puya`). Required unless `--no-puya`. |
| `--no-puya` | Stop after the frontend: write `awst.json`, `options.json` and the manifest (phase `frontend-only`). |
| `--dump-awst` | Also print the AWST JSON to stdout. |
| `--output-ir` | Also write Puya's intermediate representations (SSA IR, MIR, TEAL). |
| `--output-evm-abi` | Also write `<Contract>.abi.json`, solc's JSON ABI of each contract. Requires `--contract-abi evm`. |
| `--no-output-logs` | Do not write compilation logs into the output directory. |
| `--log-level <level>` | `debug`, `info` (default), `warning` or `error`. |
| `--finish-backend` | For tools that ran the backend themselves: check its artifacts in `--output-dir` and publish the manifest. Compiles nothing. |
| `--help`, `-h` | Print the options and exit. |
| `--version` | Print the compiler's version, the solc it is built on and the commit of its build, and exit. |

Each built contract produces `<Contract>.approval.teal`, `<Contract>.clear.teal`, their assembled `.bin` files and
`<Contract>.arc56.json` (and `<Contract>__runtime.*` when it is built as two programs); a contract that inherits
`LogicSig` produces `<Contract>.teal` and `<Contract>.bin` ([logic signatures](logic-signatures.md)). Once per run: `awst.json`,
`options.json` and `puya-sol.log`. Every successful run writes `artifact-manifest.json` with the size and SHA-256 of
each artifact, and with `--child-programs-via-box` the contracts created from a box (`childPrograms`). A compile that fails before the backend leaves
no manifest; one whose backend fails leaves it at phase `frontend-ready`, listing only `awst.json` and `options.json`.

## Solidity semantics

| Option | Meaning |
|---|---|
| `--codegen <via-ir\|legacy>` | Which solc pipeline's semantics to follow (default `via-ir`): evaluation order, constructor and initializer order, modifier lowering. Pass the one the source is normally compiled with. |
| `--revert-strings <default\|strip>` | As solc's option: `strip` reverts string reasons with no data; custom errors keep their payload, as in solc. |
| `--evm-version <name>` | The EVM version solc checks against, `homestead` to `osaka` (default `osaka`, solc's); solc's experimental `amsterdam` and `@future` are refused. |

## ABI and wire format

| Option | Meaning |
|---|---|
| `--contract-abi <arc4\|evm>` | The application's call interface. `arc4` (default): ARC-4 methods described by ARC-56. `evm`: the 4-byte keccak selector in `ApplicationArgs[0]` and one EVM ABI body in `ApplicationArgs[1]`, returns as EVM ABI data. `evm` implies `--evm-selectors`. |
| `--events <arc28\|evm>` | What `emit` logs: an ARC-28 event described in ARC-56 (default), or solc's topics and ABI data. `evm` costs a 32-byte topic per event. |
| `--evm-selectors` | Solidity-visible selectors, interface IDs and `msg.sig` use keccak as on EVM. ARC-4 selectors remain the routing key in the ARC-4 profile. |
| `--evm-calldata-routes` | ARC-4 profile: every method also accepts EVM calldata (`[keccak selector, ABI body]`) and answers in EVM ABI, for callers using `.call(abi.encode*(...))`. About 50-100 bytes per method. |

## Memory and storage

| Option | Meaning |
|---|---|
| `--evm-memory-slots <N>` | Scratch slots used for Solidity memory, 4 KiB each (default 5 = 20 KiB, at most 234). See the [memory model](../internals/memory-model.md). |
| `--no-memory-promotion` | Keep every memory object in scratch memory instead of promoting provably private ones to the stack. |
| `--storage-hash <keccak\|sha256>` | How mapping and dynamic-array slots are derived. `keccak` (default) gives solc's slot numbers; `sha256` is cheaper per key but slot numbers no longer match solc. Refused when assembly computes storage slots. See the [storage format](../internals/storage-format.md). |

## Backend and opcode budget

| Option | Meaning |
|---|---|
| `--optimization-level <0\|1\|2>` | Puya's optimization level (default 2). |
| `--ensure-budget <f:N>` | Insert `ensure_budget(N)` at the start of function `f` (public getters and `__postInit` included). A bare name matches every overload; `f(uint256)` selects one. Repeatable; an unmatched name is an error. |

## EVM environment values

EVM-only environment values are never invented. These options supply them explicitly:

| Option | Meaning |
|---|---|
| `--evm-chain-id <N>` | The uint256 `block.chainid` returns. Without it, the network's `GenesisHash` read as a uint256 (which needs `--allow-divergence block-chainid`). |
| `--evm-block-gas-limit <N>` | The uint256 `block.gaslimit` returns. Without it, `GroupSize x 700`, the group's pooled app-call budget when every transaction is an app call (which needs `--allow-divergence block-gaslimit`). |
| `--evm-coinbase <addr>` | The 20-byte hex address `block.coinbase` returns. Without it, the zero address (which needs `--allow-divergence block-coinbase`). |

## Acknowledging divergences

Behaviour the compiler knows the AVM cannot reproduce is a compile error by default. `--allow-divergence <name>`
accepts one named adaptation; it is repeatable and there is no "allow everything" switch. The known differences that
compile without an error are documented in [Known limitations](known-limitations.md) and under
[EVM divergences](../evm/index.md).

| Name | Accepts |
|---|---|
| `block-chainid` | `block.chainid` as the network's `GenesisHash` (or set `--evm-chain-id`). |
| `block-difficulty`, `block-prevrandao` | `block.difficulty` / `block.prevrandao` as the Algorand block seed for `FirstValid - 1`: known in advance and caller-selectable, not secure randomness. |
| `block-basefee` | `block.basefee` returning zero. |
| `block-blobbasefee` | `block.blobbasefee` returning zero. |
| `block-gaslimit` | `block.gaslimit` as `GroupSize x 700` (or set `--evm-block-gas-limit`). |
| `block-coinbase` | `block.coinbase` returning the zero address (or set `--evm-coinbase`). |
| `tx-gasprice` | `tx.gasprice` as the transaction fee in microAlgos. |
| `address-balance-units` | `address.balance` in microAlgos rather than wei. |
| `gasleft` | `gasleft()` as the remaining AVM opcode budget. |
| `delegatecall` | `delegatecall` (Solidity or Yul) compiling, then failing when reached. `--delegate-calls` emulates it instead. |
| `low-level-call-outcome` | A low-level call returning `true` only after its inner transaction succeeds: a failed inner transaction aborts the whole call, so `false` never comes back. |
| `try-catch` | `try`/`catch` with its `catch` clauses dropped: a failed inner transaction aborts the outer one. |
| `staticcall` | Accepted without the flag (a warning): static calls are ordinary inner calls and are not enforced read-only. |
| `msg-value-units` | Accepted without the flag (a warning): `msg.value` in microAlgos rather than wei. |
| `call-gas` | Accepted without the flag (a warning): a call's `gas` option evaluated and ignored. |

An acknowledged divergence is not printed again: it is recorded in `puya-sol.log` as a `note`, and printed with
`--log-level debug`. The three accepted without the flag warn until it is passed.

See [compiler enforcement](../evm/compiler-enforcement.md) for the policy.

## Exit status

| Status | Meaning |
|---|---|
| 0 | Every program was built (`--no-puya`: the frontend's artifacts were written). |
| 1 | The sources did not compile: an error from solc or puya-sol, printed with its location where it has one. |
| 2 | A usage error: an unknown or incomplete option, or no `--source` or `--puya-path`. |
| 3 | The backend failed, or left artifacts that do not check out; its output is in `puya-sol.log` too. |
| 128 + n | Interrupted by signal n. |

A run prints its warnings and errors, and a line for each program built with its size; the steps in between, and the
backend's own progress lines, show with `--log-level debug`. puya-sol's own warnings and errors come in source order,
by file and line, after solc's and before the backend's. Everything goes to stderr: stdout carries only the
JSON of `--dump-awst`.

## Cross-chain accounts (EVM profile)

| Option | Meaning |
|---|---|
| `--xchain-template <hex>` | The LogicSig template whose account an EVM identity controls, in place of the default (xchain-accounts' `AlgoXEvmLsig`). Version 12 or lower; requires `--contract-abi evm`. |
| `--xchain-placeholder <hex>` | The 20-byte owner placeholder inside the template (default `ee` x 20). A value other than the default requires `--xchain-template`. |

See [address identity](../evm/address-identity-evm.md).

## Contract creation and size

| Option | Meaning |
|---|---|
| `--child-programs-via-box` | `new C()` loads the child's program from a `__cp_<Child>` box the deployer provisions, instead of embedding it. Keeps a deploying contract under the program-size limit. |
| `--creation-runtime-separation` | A contract whose constructor is deferred to `__postInit` is built as a creation program `<C>` and a runtime program `<C>__runtime`; `__postInit` is the `UpdateApplication` call that installs the runtime program. Neither program carries the other's code. Contracts that are delegatable or call themselves, every contract under `--child-programs-via-box`, and contracts created with `new` keep one program. |

## Delegate calls and libraries

| Option | Meaning |
|---|---|
| `--delegatable` | Every contract can be the target of a `delegatecall`: it publishes its runtime program (the `__cp_$delegate` box), and a caller runs a transient copy of it against the caller's own storage, escrow and message context. Implementations and linked libraries compile with it. |
| `--delegate-calls` | Every contract can make delegatecalls (`delegatecall`, Yul `delegatecall`, `--link-library` calls): it creates the copies of the targets, which work on its boxes. Proxies compile with it. Without it a `delegatecall` is an error. |
| `--self-calls` | A contract that calls itself (`this.f()`, `address(this).call`) is built as `--delegatable` and `--delegate-calls` build it, that contract alone: each such call runs in a transient copy of its program. Without it (or both) a call of a contract to itself is a compile error. |
| `--delegatable-children` | With `--delegatable`: every contract created with `new` can be a `delegatecall` target (by default only children whose code delegates). |
| `--link-library <name>` | With `--delegatable` and `--delegate-calls`: calls to library `<name>`'s public and external functions call its deployed application (`TMPL_LIB_<name>`) instead of inlining them. Repeatable. |
| `--delegate-routes` | With `--delegatable`: delegate copies load the program box their target names for the calldata selector (`"__cp_r" ++ selector`), else `__cp_$delegate`. Lets a target too large for one program publish several programs over one storage layout, each serving some selectors; the deployer writes those boxes (the compiler does not split contracts). |
| `--reuse-delegate-copies` | With `--delegate-calls`: a `delegatecall` reuses the copy an earlier call to the same target created, instead of creating and deleting one per call. |

## Experimental

This is an unfinished prototype; do not use it for deployments.

| Option | Meaning |
|---|---|
| `--reentrant-calls` | Re-entrant calls (A calls B, B calls A back) run in per-depth frame applications of the re-entered program, up to 8 deep, whose storage writes are copy-on-write overlays in their own boxes, merged by the caller on return. A program that can be re-entered needs `--delegatable` (and `--evm-calldata-routes` under ARC-4). |
