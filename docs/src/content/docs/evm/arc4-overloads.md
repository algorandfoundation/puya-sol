---
title: "Overloads that share an ARC-4 signature (ARC-4 profile)"
description: "Overloads that collide on one ARC-4 signature are a compile error."
---

## In short

- In the ARC-4 profile integers of up to 64 bits and enums travel as `uint64`, signed integers as their unsigned width, and a user-defined value type as its underlying type.
- Overloads that differ only in such types (`f(uint8)`/`f(uint64)`) are a compile error naming both functions.
- Rename one, or compile with `--contract-abi evm`; `--evm-selectors` does not change ARC-4 routing.

## Details

The ARC-4 profile routes public functions by their ARC-4 method signature, and
that signature maps several Solidity types onto one wire type: integers of up
to 64 bits travel as `uint64` (the declared width is range-checked on entry), and so do enums,
signed integers as their unsigned width, and a user-defined value type as its
underlying type. Overloads whose ARC-4 signatures (name, parameter types and result types) coincide after
this mapping (`f(uint8)` and `f(uint64)`, `g(int256)` and `g(uint256)`, `h(UD60x18)` and `h(SD59x18)`, whose
underlying `uint256` and `int256` both travel as `uint256`; each pair with the same results) would share one
selector, so the contract fails to compile
with an error naming both functions (an enum overload too, although the error's explanation does not mention enums). EVM gives each its own keccak selector.
Rename one of them, or compile with `--contract-abi evm`, whose keccak
selectors keep them distinct and match EVM (`--evm-selectors` does not change
ARC-4 routing). Publishing exact ARC-4 widths would cover only the width case
and change the wire type of every small-integer parameter, so it is not done.
