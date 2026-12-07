---
title: "EVM divergences"
description: "The deliberate, documented differences between EVM semantics and a contract compiled for the AVM."
---

These pages list the deliberate, documented differences between EVM semantics
and what puya-sol does on the AVM. Behaviour the compiler knows the AVM cannot
reproduce is a compile error unless you accept it by name with
`--allow-divergence <name>`; a few accepted differences compile with a warning,
and the known differences that compile without one are documented on these pages
and in [Known limitations](../reference/known-limitations.md). Entries here are policy, not bugs.

## Pages

- [Compiler enforcement](compiler-enforcement.md) — how non-exact behaviour fails compilation and how `--allow-divergence` acknowledges it.
- [Block seed and calldata conventions](seed-and-calldata.md) — what `block.prevrandao`, `msg.data` and `msg.sig` return.
- [Application addresses](application-addresses.md) — the `bzero24 ++ appId` address of a contract and how it maps to its escrow account.
- [Address width](address-width.md) — 160-bit addresses in the EVM profile, 32-byte accounts in the ARC-4 profile.
- [Address identity and native value transfer (EVM profile)](address-identity-evm.md) — the 160-bit namespace, exact identities and xchain accounts, value sent to application IDs with no application, `selfdestruct`.
- [Address words (ARC-4 profile)](address-words-arc4.md) — how a 32-byte account is ABI-encoded and decoded, and `ARC4.decode`.
- [Overloads that share an ARC-4 signature (ARC-4 profile)](arc4-overloads.md) — overloads that collide on one ARC-4 signature are a compile error.
- [Selectors and interface IDs (ARC-4 profile)](arc4-selectors.md) — ARC-4 selectors and interface IDs differ from solc's keccak values.
- [Transient words and addresses](transient-words.md) — transient storage as boxes, and how transient addresses are packed.
- [Bounded buffers, precompiles and call results](buffers-precompiles-calls.md) — Yul memory limits, `msg.value` units, supported precompiles and return-data handling.
- [Inline-Yul boundary](inline-yul-boundary.md) — which Yul operations compile and which are unsupported.
- [Wire conventions](wire-conventions.md) — ARC-4 widths, event formats, custom errors, calldata validation and panic codes.
- [Costs the escrow pays](costs-the-escrow-pays.md) — the minimum balances the application escrow pays instead of the caller, and the inner-transaction fees the caller pays.
- [Transient storage scope](transient-storage-scope.md) — transient storage lasts one application call, not one transaction.
- [Constructors, calls and other differences](other-entries.md) — constructors, `delegatecall`, self-calls, reentrancy, low-level calls, balances and other individual entries.
