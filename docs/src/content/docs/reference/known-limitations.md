---
title: "Known limitations"
description: "Valid Solidity that puya-sol does not compile, or runs differently from solc, in this release."
---

This page lists what this release does not compile, or runs differently from solc, that a contract is most likely to
meet. The differences the AVM imposes on Solidity that are known are described under
[EVM divergences](../evm/index.md); the entries below link there where a page has the details. Behaviour the compiler
knows the AVM cannot reproduce is otherwise a compile error unless accepted by name with `--allow-divergence`.

## Runs differently from solc

### `block.number` and `block.timestamp`

`block.number` is the Algorand round, which lasts a few seconds where an Ethereum block lasts twelve, and
`block.timestamp` is the previous block's timestamp. Both compile without a warning. A contract that counts time in
block numbers (a timelock delay, a vesting schedule, a voting period) needs its constants reviewed. See
[Constructors, calls and other differences](../evm/other-entries.md).

### An unused `uint64` operation loses its overflow check

A checked `uint64` `+`, `-`, `*` or `**` whose result is never used returns normally where solc reverts with
`Panic(0x11)`. This happens to an expression statement (`a - b;` with `a < b`) at `--optimization-level 2`, and to an unused local
(`uint64 c = a * b;`) at every optimization level. The compiler relies on the AVM's own overflow trap, and Puya's
optimizer removes an unused AVM operation together with its trap. A used result keeps its check; narrower and 256-bit
integer types, division and modulo are not affected. The compiler gives no warning. See
[Constructors, calls and other differences](../evm/other-entries.md).

### Call data packed by hand around an ARC-4 selector

Under the ARC-4 profile, `f.selector` is the ARC-4 selector ([Selectors and interface IDs](../evm/arc4-selectors.md)).
Call data built around it by hand, such as `abi.encodePacked(this.f.selector, abi.encode(a, b))`, or
`abi.encodeWithSelector(s, ...)` with the selector held in a `bytes4` local, reaches `f`'s ARC-4 route, which reads
each argument from its own application argument in ARC-4 encoding. That works only when `f` takes one argument whose
ARC-4 encoding is as long as its ABI encoding (a `uint256`, or a struct of `uint256` fields). With a `uint8`, a `bytes`
or a second argument the call fails and aborts the whole transaction; the compiler gives no warning. Name the function
in the call instead (`abi.encodeCall(I.f, (...))`, or `abi.encodeWithSelector(I.f.selector, ...)` written in the call),
or compile with `--evm-selectors`. See the low-level call entry in [Constructors, calls and other differences](../evm/other-entries.md).

### `msg.data` of a call over 4,096 bytes

Since consensus v42 a call carries up to 4,096 bytes in each application argument and 16,384 in all. `msg.data` is
one AVM value, the selector and the application arguments joined (under the EVM profile, the selector and the ABI
body), and an AVM value holds at most 4,096 bytes. A call whose `msg.data` would be longer fails where the program
reads it (`concat produced a too big (4100) byte-array`) and aborts the whole transaction, where solc's code returns
the call data. A function that does not read `msg.data` takes the longer call, with one exception: under
`--contract-abi evm`, a function with `calldata` parameters whose contents are read on access (such as
`bytes calldata`) reads them from the selector and the body joined as `msg.data` is, so its body may hold at most
4,092 bytes.

### The application pays for all new storage

The application's account pays the minimum balance of every box a storage write creates or grows, so any caller can
make it pay; on the EVM the sender pays for a new slot. Fund the account ahead for the storage the contract will grow
into. See [Costs the escrow pays](../evm/costs-the-escrow-pays.md).

### A stored internal function pointer keeps 64 bits

A function pointer that inline assembly assigns a word above 2^64 - 1 (`0x10000000000000005`) keeps the word in a
local and its copies, as on solc. Written to storage or to a memory struct and read back, it is 2^64 - 1. solc reads
back the low 64 bits (`5`) from storage; from memory, `5` under legacy codegen and the whole word under via-IR.
Solidity leaves these bits unspecified. See [dirty narrow values](../evm/other-entries.md).

### Limits the EVM does not have

A contract that compiles can still meet the AVM's limits at run time, where the EVM has none or other ones: 700
opcodes of budget per application call (pooled over the group), 256 inner transactions per group, application calls
nested at most 8 deep, 1,024 bytes of logs per call, no re-entrant calls (A calls B, B calls A aborts), 20 KiB of
memory per call by default (at most 936 KiB, never freed during the call), and 16 KiB of program. [Costs and limits](costs-and-limits.md) gives each with what to do about it.

## Compile errors

- **An `address` as 160 bits under the default profile.** Under `--contract-abi arc4` an `address` is the 32-byte
  Algorand account, so `uint160(addr)`, `bytes20(addr)`, `abi.encodePacked(addr)` and an address packed beside
  other fields in one storage slot (`address private _owner; bool private _paused;`, the layout of a contract that
  inherits OpenZeppelin's `Ownable` and `Pausable`) are compile errors. Give the address a slot of its own, or compile
  with `--contract-abi evm`; see [address width](../evm/address-width.md).
- **Blake2f and point evaluation.** Precompiles 9 and 10 are compile errors, and modexp (5) accepts only 32-byte
  operands. See [Bounded buffers, precompiles and call results](../evm/buffers-precompiles-calls.md).
- **Values over 4,096 bytes**, the largest value the AVM holds:
  - a fixed array over 4,096 bytes (`uint256[129]`) passed as an external argument, hashed (`keccak256(abi.encode(a))`)
    or logged (`emit E(a)`) is a compile error. Copied into a memory variable first, the same operations compile and
    fail at run time;
  - a `bytes` or `string` constant over 4,096 bytes, such as an on-chain SVG, fails in Puya with
    `bytes constant exceeds stack size limits`.

## Programs the backend rejects

Puya, the backend, refuses or fails on some programs that solc compiles. The message comes from Puya:

| Program | Puya's message |
| --- | --- |
| A loop that never exits, such as `while (true) { x = 1; }` | `infinite loop detected` |
| A function whose body only calls itself | `critical: jump 'callsub' to start of same instruction cannot be encoded` |
| A function with more than 255 values live at once, such as 300 locals | `critical: ValueError: 'n' must be <= 255: 256` |
| A contract with several hundred public functions under the ARC-4 profile (261 failed): the method router holds one value per method | `critical: ValueError: 'n' must be <= 255: 261` |
| A function with thousands of branches, such as 3,000 conditional assignments | `critical: RecursionError: maximum recursion depth exceeded` |
| An `else if` chain of about 115 branches or more, or one expression that sums about 80 checked terms | `critical: deserialization failed: maximum recursion depth exceeded` |
| Statements after a call that cannot return: to a public function whose Yul block ends in `return(...)`, or to an internal function that always `selfdestruct`s | `critical: explicit condition check(s) removed during TEAL optimization` |
| A program of more than 32 KB with a branch longer than 32 KB | `format requires -32768 <= number <= 32767` |

On the EVM, a contract with either of the first two deploys and fails when the function is called. A program of more
than 32 KB is also over the AVM's 16 KiB limit ([Program size](../getting-started/compiling.md#program-size)).

A function with many values live at once can also take minutes to compile at `--optimization-level 2` (the default): a
RIPEMD-160 implementation takes about 4 minutes, and 2 seconds at `--optimization-level 1`, which avoids it.

## The ARC-56 app spec

- Under the ARC-4 profile, `bareActions` lists nothing, although the program answers a bare create and, with
  `receive()` or `fallback()`, bare calls. A typed client generated by `algokitgen-py` offers no bare create.
- An event without arguments (`event Ping();`) is logged but not listed in `events`.
- A named return list such as `returns (uint256 a, uint64 b)` is published as a bare tuple, without its names
  (`returns (bytes32 a, bytes32 b)` is published as a struct with them).
