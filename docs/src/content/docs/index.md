---
title: "Algorand Solidity"
description: "A Solidity compiler for the Algorand Virtual Machine."
template: splash
hero:
  tagline: "Write Solidity, deploy to Algorand seamlessly, and bring all of Algorand's power to your contracts, post-quantum Falcon signatures included."
  actions:
    - text: "Get started"
      link: "/puya-sol/getting-started/building/"
      icon: right-arrow
---

`puya-sol` compiles Solidity to TEAL for the AVM (version 13). It parses and type-checks your source with the pinned
solc 0.8.39 frontend, lowers it to Puya's AWST, and lets [Puya](https://github.com/algorandfoundation/puya) optimize
and emit the program and its ARC-56 app spec.

```mermaid
flowchart LR
    sol[".sol"] -->|puya-sol| awst["AWST JSON"]
    awst -->|puya| out["TEAL + ARC-56"]
```

## What you get

- **Solidity as written.** Inheritance, modifiers, libraries, structs, mappings, `abi.encode*`, custom errors, events
  and inline assembly (Yul) compile to one Algorand application per contract.
- **solc's semantics.** Evaluation order, checked arithmetic, memory layout and storage slot numbers follow solc
  (via-IR by default, legacy on request).
- **Two ABI profiles.** ARC-4 methods for Algorand clients, or Solidity's EVM ABI for ports that must keep it.
- **Differences are compile errors unless you accept them.** Behaviour the compiler knows the AVM cannot reproduce
  is a compile error unless you accept it by name with `--allow-divergence`. A few accepted differences compile with a
  warning (static calls are not read-only, `msg.value` is in microAlgos), and the known differences that compile
  without one are documented in [Known limitations](reference/known-limitations.md) and under
  [EVM divergences](evm/index.md).

## Status

This is a pre-release. The compiler has not been audited
([security considerations](reference/security-considerations.md)), and its options and outputs can still change.

- **How it is tested.** solc's semantic tests run on a local network against solc's own expected values; solc's
  syntax tests; and the transaction histories of deployed contracts replayed call for call against an EVM
  ([testing](contributing/testing.md), [chainwide replays](contributing/chainwide-replays.md)).
- **What does not fit.** The AVM holds an application's programs to 16 KiB, and the largest contracts of some
  protocols are over it and cannot be deployed as one application: Uniswap V3's pool and position manager, Uniswap
  V4's PoolManager, Aave V4's hub and spoke, CCIP's ramps and fee quoter, Polymarket's CTF Exchange v2
  ([program sizes](contributing/chainwide-replays.md#program-sizes)). Uniswap V2, CCTP and Polymarket v1 fit.
- **What differs from the EVM** is listed in [Known limitations](reference/known-limitations.md) and under
  [EVM divergences](evm/index.md).

## Start here

- [Build the compiler](getting-started/building.md)
- [Compile and deploy your first contract](getting-started/first-contract.md)
- [Glossary and EVM to AVM at a glance](reference/glossary.md)
- [CLI reference](reference/cli.md)
- [The AVM library](reference/avm-library.md) and [logic signatures](reference/logic-signatures.md)
- [Costs and limits](reference/costs-and-limits.md) and [known limitations](reference/known-limitations.md)
- [Security considerations](reference/security-considerations.md) for deployers and auditors
