---
title: "Compiling contracts"
description: "Sources and imports, outputs, ABI profiles and size limits."
---

```bash
build/puya-sol \
  --source path/to/Contract.sol \
  --output-dir out \
  --puya-path puya/.venv/bin/puya
```

Every option is listed in the [CLI reference](../reference/cli.md).

## Sources and imports

Pass each entry file with `--source` (repeatable) and the source root with `--import-path`, so explicit files and
imports resolve to the same solc source units. For alternate import spellings use `--remapping alias=canonical-name`.
Source text reaches the pinned Solidity frontend unchanged, so an incompatible version pragma is a compile error,
as in solc.

Artifact filenames use the short contract name. When two built contracts share a name, each is written under its
fully qualified name with `/`, `:` and `.` replaced by `_`, as solc does: contract `C` of `A.sol` becomes `A_sol_C`.
A name too long for a file name is a compile error ([`--output-dir`](../reference/options.md#--output-dir-dir) gives the
limits).

## Outputs

For each deployable contract, `--output-dir` receives:

- `<Contract>.approval.teal` and `<Contract>.clear.teal`, and their assembled `.bin` files;
- `<Contract>.arc56.json`, the ARC-56 app spec;
- with [`--output-evm-abi`](../reference/options.md#--output-evm-abi), in the EVM profile, `<Contract>.abi.json`:
  solc's JSON ABI of the contract;
- a contract built as two programs (`--creation-runtime-separation`, `--delegatable`, or one that calls itself under
  `--self-calls`) also has `<Contract>__runtime.*` files. Under `--creation-runtime-separation`,
  `<Contract>__runtime.arc56.json` is the one that lists the contract's methods
  ([details](../reference/options.md#--creation-runtime-separation)).

The options that change a contract's outputs also change how it is deployed: see
[deploying contracts](deploying.md).

A contract that inherits `LogicSig` from `libs/AVM.sol` is a [logic signature](../reference/logic-signatures.md)
and produces only `<Contract>.teal` and `<Contract>.bin`.

Once per run it also receives `awst.json`, the frontend's output, the first thing to inspect when generated code
looks wrong (written on one line; `jq . awst.json` formats it); `options.json`, the options passed to Puya;
and `puya-sol.log`, the compilation log (not with `--no-output-logs`). `awst.json` names each source by its solc
source unit name, as the compiler's messages do, written as a rooted path because the backend takes no other
(`src/Token.sol` is `/src/Token.sol` there, and in a message of the backend): the same sources give the same file
wherever the project is checked out. `options.json` holds the path of the output directory.

`artifact-manifest.json` records the byte length and SHA-256 of every artifact, and under `compiler` the version
of the compiler that wrote them, its solc and its commit. Its phase is `backend-complete` only
after a successful, validated backend run; `frontend-only` and `frontend-ready` record frontend output only. A compile
that fails before the backend leaves no manifest; one whose backend fails leaves it at phase `frontend-ready`.
The hashes of `awst.json` and `options.json` are taken when the frontend writes them and not checked again after the
backend, so give each compile its own `--output-dir` when several run at once.
Under `--contract-abi evm` it also lists each contract's lifecycle routes (`__postInit(...)`,
`__provisionChildProg(...)`) with their signature, selector and the `OnCompletion` each call needs (`NoOp`, or
`UpdateApplication` for a creation program's `__postInit`), which that profile does not describe in ARC-56.

## Choosing an ABI profile

| | `--contract-abi arc4` (default) | `--contract-abi evm` |
|---|---|---|
| Public functions are | ARC-4 methods | Solidity functions routed by keccak selector |
| Call arguments | ARC-4 encoded, one per application argument | `[selector, EVM ABI body]` |
| Return values | ARC-4 return log | EVM ABI data in the return log |
| Events (`emit`), with the default `--events arc28` | ARC-28 logs, listed in the ARC-56 file | ARC-28 logs; the ARC-56 file lists no events (nor methods) |
| The file that describes the calls | `<Contract>.arc56.json` | `<Contract>.abi.json`, solc's JSON ABI, written with `--output-evm-abi` |
| `address` inside the program | the 32-byte Algorand account | 160 bits, as on EVM |
| Who `msg.sender` can be | any account or application | an Ethereum key through its xchain account `A(E)`, or an application; reading it for an Algorand account reverts |
| Use it for | contracts called by Algorand clients | ports that must keep Solidity's ABI, used by Ethereum-key holders |

In the EVM profile every address is an exact 160-bit identity: an Ethereum key E is paid at, and calls from, the
LogicSig account `A(E)` of xchain-accounts' template (see [address identity](../evm/address-identity-evm.md)).
`abi.encode*` and `abi.decode` are EVM ABI operations in both profiles.

A contract that must serve both kinds of caller, ARC-56 clients and callers that send EVM calldata, is built in the
ARC-4 profile with [`--evm-calldata-routes`](../reference/options.md#--evm-calldata-routes): every method keeps its
ARC-4 route, which the ARC-56 file describes, and also answers a call of the form `[keccak selector, EVM ABI body]`
in EVM ABI, at about 50-100 bytes per method (a method whose types have no EVM ABI form answers ARC-4 calls only).
The program stays an ARC-4 one: its `address` is the 32-byte account ([address width](../evm/address-width.md)). A
port that needs 160-bit addresses, for storage packing or for keccak and EIP-712 hashes that match the EVM's, needs
the EVM profile.

For explicit ARC-4 value encoding, the bundled library
([`libs/AVM.sol`](../reference/avm-library.md)) offers two type envelopes:

```solidity
import {ARC4} from "libs/AVM.sol";

bytes memory wire = ARC4.encode(abi.encode(a, b));
(uint16 x, address y) =
    abi.decode(ARC4.decode(wire), (uint16, address));
```

These nested shapes are recognised by the compiler and do no intermediate EVM ABI work; any other use of the
helpers is a compile error. Integer widths on the wire follow the Solidity types, so cast literals (`uint16(1)`).

## Following solc's semantics

The compiler follows solc's via-IR pipeline by default: evaluation order, cleanup, copy points, constructor and
initializer order. Pass `--codegen legacy` for code normally compiled with the legacy pipeline. `--revert-strings strip`
and `--evm-version` mirror solc's options.

Behaviour the compiler knows the AVM cannot reproduce is a compile error unless you accept it by name with
`--allow-divergence <name>`, and some EVM features are always errors (`type(C).creationCode`, salted
`new C{salt: ...}`, assembly `return`/`stop` during construction). A few accepted differences compile with a warning,
and the known differences that compile without one are documented in
[Known limitations](../reference/known-limitations.md) and under [EVM divergences](../evm/index.md).

## Program size

The approval and clear programs together may take at most 16 KiB (2 KiB plus up to seven extra 2 KiB pages,
requested at creation), and the compiler does not split contracts. A contract that creates others with `new C()` embeds their programs; `--child-programs-via-box`
loads them from a box instead, which keeps the creating contract smaller. `--creation-runtime-separation` builds a
contract whose constructor is deferred as a creation program and a runtime program, so neither carries the other's
code. `--link-library` (with `--delegatable` and `--delegate-calls`) calls a deployed library instead of inlining it. Program bytes above
8 KiB are charged an extra fee at creation and count against the create transaction's box I/O budget.

A program over the limit still compiles, and the run ends with a warning that names it:

```
warning: program Pool is 23501 bytes (approval 23497, clear 4): an application's approval and clear programs hold
at most 16384 bytes together, so the network refuses it. --creation-runtime-separation, --child-programs-via-box
and --link-library reduce a program's size (see "Program size" in the documentation)
```

The sizes are those of the emitted `.bin` files; values a deployment fills in (`TMPL_*`) come on top. A LogicSig
program over its own limit of 16,000 bytes gets the same kind of warning.
