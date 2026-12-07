---
title: "Architecture"
description: "The compiler's pipeline, the parts of the builder, and the decisions that shape it."
---

These are the decisions that shape the compiler; details live in the other Internals pages and the source.

## Pipeline

```mermaid
flowchart TD
    sol[".sol sources"] --> solc["solc: parse, type-check, Yul analysis"]
    solc -->|typed AST + facts| fe["puya-sol builder"]
    fe -->|awst.json| puya["Puya: optimize, emit"]
    puya --> teal["TEAL programs"]
    puya --> arc56["ARC-56 app spec"]
```

solc does all name resolution, typing and analysis; the builder only lowers. Puya owns optimization and code
generation.

## Inside the builder

```mermaid
flowchart TD
    main["driver/"] --> awstb["program/<br/>AWSTBuilder: programs, postpasses/"]
    awstb --> session["analysis/<br/>CompilationSession, SourceAnalysis"]
    awstb --> cb["program/<br/>ContractBuilder: create, __postInit,<br/>methods; router/"]
    session --> solc["solc/ facts"]
    cb --> ast["ast/<br/>constructs, values/"]
    main --> json["awst/ serializer"]
    ast --> types["types/, abi/"]
    ast --> storage["storage/"]
    ast --> memory["memory/"]
    ast --> calls["calls/"]
    ast --> yul["yul/"]
    yul --> storage
    yul --> memory
    memory --> avm["avm/"]
    storage --> avm
    calls --> avm
```

## Decisions

- **Pipeline** — solc parses and type-checks the source; the C++ builder (`src/builder/`) walks solc's typed AST and emits AWST, which the pinned Puya lowers and optimizes to TEAL. Resolved declarations, types, linearized bases and call-graph reachability come from solc rather than being re-derived. `awst.json` (or `--dump-awst`) is the hand-off and the first thing to inspect when output is wrong.
- **The builder checks the types Puya does not** — Puya pairs a call's arguments with the callee's parameters by name or position without comparing their types, and it derives the type of some nodes (a tuple item, a field, an assignment, a submitted transaction group) from their children, so the type the builder wrote there is read by builder passes only. The builder compares both on the finished AWST (`src/awst/TypeCheck.cpp`); a disagreement is an internal compiler error.
- **Semantics follow solc's via-IR pipeline** — evaluation order, cleanup and copy points match via-IR by default; `--codegen legacy` follows the legacy pipeline instead.
- **Two ABI profiles** — `--contract-abi arc4` (the default) exposes ARC-4 methods and ARC-56 metadata; `--contract-abi evm` carries a keccak selector and canonical EVM ABI data in the application arguments and return log. `abi.encode*`/`abi.decode` are EVM ABI operations in both.
- **One application per contract** — inheritance is flattened into the emitted program, internal and library functions become subroutines, a function's modifiers become a chain of subroutines around its body, and public functions are routed methods. A library in a source file whose public and external functions can all be called through the ABI is also emitted as its own application program (one function that takes or returns a storage reference keeps the library from being one, unless `--delegatable`; the compiler says so in a warning); calls go to that application only when `--link-library` names the library, otherwise its functions are compiled into the caller.
- **Deferred constructors** — a contract that has a constructor (its own or a base's) or a non-constant state-variable initializer, or whose immutable initializers reach code that needs the created application, runs its construction in `__postInit`, a call after the create transaction. Only the creator may send it; under `--delegatable` or `--delegate-calls`, the deployer the create call names. Under `--creation-runtime-separation`, `__postInit` is an `UpdateApplication` call that installs the runtime program `<C>__runtime`. See [EVM divergences](../evm/index.md).
- **Storage is solc's slot layout in boxes** — every word keeps its EVM slot number: every 64 slots share one page box named by the page's first slot, declared variables' pages keeping their words and hashed pages (mapping entries, dynamic arrays) holding only the words written; only immutables are global state. Missing storage reads as zero, writing zero to unwritten storage allocates nothing, and `sload`/`sstore`, `.slot` and typed code address the same words. Large declarations are accessed element by element, never materialized whole. See [the storage format](storage-format.md).
- **Memory uses solc's word geometry** — objects keep solc's 32-byte scalars, lengths and pointers in scratch space, and stay on the stack only when nothing writes them and size, aliasing and observation allow it (`--no-memory-promotion` keeps everything in scratch). Assembly memory spans scratch slots across 4,096-byte boundaries; `--evm-memory-slots` sizes the region (default 5 slots, 20 KiB; maximum 234). See [the memory model](memory-model.md).
- **Inline assembly** — Yul memory and storage operations (including `msize()`), `callvalue()`, `log0`–`log4`, arithmetic, [user functions](../evm/inline-yul-boundary.md) and recognized precompile calls have explicit lowerings in `src/builder/yul/`. EVM-only operations follow the same fidelity policy as Solidity code; accepting an assembly block does not establish EVM equivalence.
- **An application has one address** — `address(this)`, contract values and an application caller's `msg.sender` are all `bzero24 ++ itob(appId)`; payments, balances and ASA operations resolve it to the application's escrow (`algosdk.logic.get_application_address(id)`). See [application addresses](../evm/application-addresses.md).
- **Calls between contracts are inner transactions** — external calls are inner application calls, `new C(...)` creates an application with an inner transaction (children are embedded, or loaded from a box with `--child-programs-via-box`), and `this.f()` self-calls run through a copy. A failed inner call aborts the whole transaction, so `catch` clauses cannot recover; static calls are not enforced read-only; salted `new C{salt: …}` (CREATE2) is unsupported because application IDs come from a global counter.
- **Delegate calls are emulated on request** — AVM cannot execute foreign code in the caller's storage context. By default `address(...).delegatecall(...)` fails compilation (with `--allow-divergence delegatecall` it compiles and reverts when reached); under `--delegate-calls` (the callee built with `--delegatable`) the callee's program runs as a transient copy against the caller's storage, escrow and message context.
- **Transient storage follows solc's layout** — typed and raw `tload`/`tstore` share one word codec, scoped to one application call. See [transient words](../evm/transient-words.md).
- **Tokens compile to applications** — ERC-20/721/1155 logic keeps its own state and methods; Algorand assets are available explicitly through the bundled standard library, with no automatic ERC-to-ASA translation.
- **Program size** — AVM program-size limits apply and there is no automatic contract splitting. `--creation-runtime-separation`, `--child-programs-via-box` and `--link-library` keep code out of a program.
