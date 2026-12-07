---
title: "Block seed and calldata conventions"
description: "What `block.prevrandao`, `block.difficulty`, `msg.data` and `msg.sig` return."
---

## In short

- `block.difficulty` and `block.prevrandao` need `--allow-divergence block-difficulty` / `block-prevrandao` and return the Algorand seed at `FirstValid - 1`: known in advance, not secure randomness.
- In the EVM profile `msg.data` is the selector plus the ABI body; in the ARC-4 profile it is the method's selector followed by its ARC-4-encoded arguments.
- `msg.sig` is the first four bytes of `msg.data`, right-zero-padded; in a constructor calldata is empty and the selector is zero.

## Details

`block.difficulty` and `block.prevrandao` (including their Yul opcodes), when explicitly opted in (`--allow-divergence block-difficulty`, `block-prevrandao`), read the
Algorand seed of round `FirstValid - 1`.
This lies in the AVM block-read window independently of simulation/submission
timing. It is known in advance and the caller can select the validity window:
it is **not secure randomness** and does not reproduce EVM prevrandao.
A transaction whose `FirstValid` is 0 or 1 has no such round to read and fails;
only the first thousand rounds of a network accept one.

Under `--contract-abi evm`, `msg.data` is the 4-byte selector followed by the
ABI body: the call's two application arguments, joined. Nothing else of the
transaction is part of it (an xchain account's owner claim travels in the
note). Under the ARC-4 profile, `msg.data` in a method is its 4-byte ARC-4
selector followed by its ARC-4-encoded arguments, joined in the order of the
application arguments. A call that matches no method and reaches `fallback`
has the same value as its call data: the application arguments, joined (the
selector and ABI body of an EVM-style call are two of them). The fallback's
`bytes calldata` parameter, `msg.data` and the assembly call data are that
one value. `msg.sig` is the first four
bytes of `msg.data`, padded on the right with zeros when it is shorter. In a
constructor, `msg.data` is empty and `msg.sig` is zero.
