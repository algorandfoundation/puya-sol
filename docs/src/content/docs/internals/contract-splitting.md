---
title: "Contract splitting"
description: "The uros splitter: how a contract over the AVM program-size limit is split into chunks and served as one application."
---

> **This lives only on a branch.** The splitter is in the Puya fork
> [`Argimirodelpozo/puya`, branch `uros-rebase`](https://github.com/Argimirodelpozo/puya/tree/uros-rebase)
> (`src/puya/ir/uros/`, `src/_uros_lib/`, `examples/uros/`). The puya-sol flags that drive it for Solidity
> (`--split-forward`, `--split-child`, `--split-calls`) are on the puya-sol branch `pr/reentrant-calls`. The pinned
> Puya on main does not include it.

## Why split

An application's approval and clear programs together may take at most 16 KiB: 2 KiB plus up to seven extra 2 KiB
pages, requested at creation. Large contracts exceed it (Aave V4's SpokeInstance compiles to 30.9 KB, Uniswap V3's
pool to 27.5 KB). The uros splitter keeps one application, one address and one storage, and changes which code that
application runs per call.

## The design

The splitter runs inside Puya, on the IR after SSA construction and before optimization. It copies the contract into:

- a **shell**: every split method stubbed. It carries the full ABI under the contract's name (what clients compile
  against) and is the program the application is created with;
- one **chunk** per group of methods: that group's methods real, every other method's dispatch cut. Each chunk keeps
  all implementations and lets Puya's per-program dead-code elimination drop what the chunk cannot reach, so a chunk
  method that calls another method internally keeps that callee's real body.

Each program is then optimized and assembled by Puya's normal pipeline, up to 16 KiB per chunk.

Two applications serve a split contract:

| Application | Role |
|---|---|
| `main` (the contract) | Created from the shell; holds the state. Its program is swapped to the chunk a call needs. The splitter grafts `uros_guard` onto it (an `UpdateApplication` is admitted only from the setup app) plus the setup app's id. |
| `setup` (`UrosSetup`) | A generic helper emitted with the contract. It holds every chunk program in its own boxes plus a selector to chunk map, and installs a chunk into `main` with an inner `UpdateApplication`, passing the program as four 4096-byte pages. |

An update takes effect on the next call, never the one that issues it, so the swap and the call are two transactions
in one group, driven from outside:

```mermaid
sequenceDiagram
    participant U as Caller
    participant S as setup (UrosSetup)
    participant M as main (the contract)
    U->>S: prepare() or install(chunk)
    S->>M: UpdateApplication: the owning chunk's program
    U->>M: the method call (real sender and arguments)
    Note right of M: runs the chunk's real body on main's state
```

## Calling a split contract

Two modes, chosen with the contract's `splitter=` option:

- **`uros` (guarded):** a split method takes the preceding `setup.prepare` call as a leading transaction argument and
  asserts it (`app_id == setup`, selector `prepare`). `prepare` reads the next transaction's selector and installs
  the chunk that owns it. A chunk left installed by an earlier call can never run a method without a fresh `prepare`
  immediately before it. ABI clients place `prepare` automatically, since it is an argument; internal calls between
  split methods pass `GroupTransactionReference(GroupIndex - 1)`.
- **`uros-planned` (install first):** no guard and no signature change. The caller's group calls
  `setup.install(chunk)` before using that chunk. Calls that reach the contract as inner transactions from other
  applications keep their selectors unchanged. Any registered chunk can be installed by anyone: it changes which
  methods `main` serves, never its state.

A method marked with the chunk name `*` stays real in the shell and in every chunk (getters other applications read in
the same group as a chunked mutator, for example).

## Solidity contracts (EVM calldata)

A puya-sol contract compiled with `--contract-abi evm` routes calls through one selector `Switch` instead of ARC-4
methods, so its split is configured by selector: the environment variable `UROS_EVM_CHUNKS` names a JSON file
`{"chunks": {"<chunk>": ["<selector hex>", ...]}}`, with `*` for selectors real everywhere and every unlisted selector
in the shell. Each chunk keeps the `Switch` cases it owns.

What a chunk does with a selector it does not own is chosen on the puya-sol side:

- by default the case falls to the rejecting default, and the caller installs the right chunk first;
- with `--split-forward` (under `--delegatable --delegate-calls --delegate-routes`), the call runs through a routed delegate copy of the
  application's own code: `"__cp_r" ++ selector` names the program box of the chunk that owns it, so a chunk serves
  every selector without a swap;
- `--split-child <Name>` and `--split-calls` cover split contracts created with `new`: the parent reads the child's
  chunk programs from its own code boxes, and switches the child to the chunk owning a selector before calling it.

## Deploying

Compiling a split contract writes the shell, one program per chunk, the setup helper, and `deploy.uros.json`: the
method (or selector) to chunk table. A deployment creates `setup` and `main`, points them at each other, creates and
writes each chunk's box in `setup`, registers the chunks and maps every selector. `examples/uros/deploy_and_call.py`
on the branch does this end to end for the example contract.

## Costs and constraints

- `main`'s program is whichever chunk ran last; there is no canonical on-chain program between calls. In the guarded
  mode the guard makes that safe; every method a caller invokes must therefore be split too.
- Installing a chunk reads its program from boxes: box I/O (2 KiB per box reference, at most 8 per transaction,
  pooled across the group) is the budget that grows with chunk size.
- Chunk boxes cost minimum balance once (about 400 µALGO per byte), refundable.
- Sizing chunks under the limit is the author's job: the assembler rejects a chunk that does not fit.

## Results

- Aave V4 joint replay (2026-10-07, `aave-v4-chaindiff/aave-uros/joint/report_v5_latest.md` on the puya-sol branch
  `chainwide-diff`): 105,687 mainnet roots, 0 mismatches, with HubInstance (21.3 KB) and SpokeInstance (30.9 KB)
  split; 22,025 of 22,027 multicall roots ran through routed delegate copies.
- Aave V4 Hub (19,723 B unsplit) split into 14 programs under 8 KB (June 2026, before the 16 KiB chunk limit).
- Uniswap V4 split builds: PoolManager swap chunk 15.8 KB, PositionManager unlockCallback 15.8 KB, UniversalRouter
  execute 16.0 KB.
