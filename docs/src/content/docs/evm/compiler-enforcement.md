---
title: "Compiler enforcement"
description: "How behaviour the AVM cannot reproduce fails compilation, and how `--allow-divergence` accepts it by name."
---

## In short

- Behaviour the compiler knows the AVM cannot reproduce is a compile error by default; the known differences that compile without one are documented under [EVM divergences](index.md) and in [Known limitations](../reference/known-limitations.md).
- To accept one, pass `--allow-divergence <name>` once per behaviour; `puya-sol --help` lists the names, and there is no catch-all.
- Fundamentally unsupported features are compile errors whatever the flags.
- An external `view`/`pure` call, `.staticcall()` or Yul `staticcall` compiles with a warning, without an `--allow-divergence` token: the AVM does not enforce read-only calls, so the callee could change state.
- `msg.value` and `callvalue()`, in microAlgos, compile with a warning, without a token.
- A `{gas: g}` call option compiles with a warning, without a token: the amount is evaluated and ignored, because an inner call cannot be given a smaller opcode budget.

## Details

Detected non-exact behavior generally fails compilation by default. A build that
accepts one must acknowledge each eligible behavior separately with
the repeatable `--allow-divergence <name>` option; `puya-sol --help` lists the
stable names, and there is no catch-all opt-in. An EVM environment value
set by its option (`--evm-chain-id`, `--evm-block-gas-limit`, `--evm-coinbase`)
compiles without the name, and each read of it warns until the name is passed.
Fundamentally unsupported features remain unconditional compile errors.

Static-call read-only enforcement is an accepted warning-only exception.
Explicit `.staticcall()`, typed external `view`/`pure` calls (including getters
and function pointers), and Yul `staticcall` emit a warning: AVM cross-contract
calls use ordinary inner application calls and may change state. They do not
require `--allow-divergence staticcall`; that token remains valid for older
scripts. This exception does not waive other call-related opt-ins. Reads of address code metadata (`.code`,
`.code.length`, `.codehash`, Yul `extcodesize`) also compile with a warning (see
[constructors, calls and other differences](other-entries.md)).

Memory objects that stay in memory keep solc's word geometry (objects no code can observe may become stack
values; see [the memory model](../internals/memory-model.md)) and storage keeps solc's slot numbers unless
`--storage-hash sha256` (see [the storage format](../internals/storage-format.md)),
but both live in AVM resources: memory in scratch slots, which inline assembly
reaches through the same arena, and storage in boxes.

The project's own test suite accepts every listed adaptation, to measure the
differences; that does not change the compiler's defaults.
