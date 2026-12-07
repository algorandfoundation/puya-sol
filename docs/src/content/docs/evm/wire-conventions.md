---
title: "Wire conventions"
description: "ARC-4 widths, event formats, custom errors, calldata validation and panic codes."
---

## In short

- ARC-4 widths: a parameter of up to 64 bits travels as `uint64`; return values and event fields keep their unsigned width and widen signed ones to `uint256`. Decode with the compiler's ARC-56 or an EVM ABI decoder.
- Events are ARC-28 by default; `--events evm` logs solc's exact event log, which ARC-56 does not describe.
- In the EVM profile the ARC-56 file lists no methods and no events; `--output-evm-abi` writes solc's JSON ABI of the contract, which describes its functions, its events as `--events evm` logs them, and the selectors of its errors.
- ARC-56 struct names: a struct keeps its Solidity name. When several structs of the compiled sources share a name, each has its own definition: one under the short name, the others under their qualified name (`L1.S`). The named results of an overloaded function are `f_<parameter tags>_Return` instead of `fReturn`.
- Custom errors carry their selector followed by an ARC-4-encoded body, not the EVM ABI body. The selector is solc's keccak selector in the EVM profile or with `--evm-selectors`; otherwise it is the first 4 bytes of SHA-512/256 over solc's error signature.
- Only `assert` and a call through an invalid internal function pointer log a `Panic`; other compiler checks fail with no revert data, on the same inputs as EVM.
- ABI coder v1 is not supported: inputs are decoded as v2, so dirty values revert.

## Details

- Two width rules, both read from a compiled contract's ARC-56:
  a **parameter** of up to 64 bits travels as `uint64` (a signed one as its
  64-bit two's complement, e.g. `int16 -2` is `0xff…fe`); a **return value or
  event field** keeps an unsigned width (`uint8` stays `uint8`, `uint128`
  `uint128`) and widens a signed one to `uint256` two's complement. A signed
  element inside an array or tuple keeps solc's spelling (`int8[]`,
  `(int8,uint24,bool)`: its same-width two's complement bytes). ARC-4 has no
  signed types and plain algosdk rejects these names, but the name is what
  tells a decoder (and the compiler's own codecs) to sign-extend; decode them
  with the compiler's ARC-56 or an EVM ABI decoder.
- `--events` (default `arc28`; `evm` adds about 46 bytes per event, mostly the
  32-byte topic0, so it is opt-in):
  `evm` logs exactly solc's event log as one AVM log: topic0 (the keccak of
  the signature, absent for anonymous events), each indexed parameter's topic
  (its ABI word; the keccak of a string/bytes, or of solc's in-place encoding
  of an array or struct: elements and members inline with no offsets or
  length words, nested `bytes`/`string` right-padded to 32 bytes, so
  `string[] indexed` and structs holding arrays are covered), then the ABI
  encoding of the other parameters, the Yul `log0`-`log4` layout. ARC-56 does
  not describe these logs. `arc28` logs an ARC-28 event (the sha512_256 selector, then the
  ARC-4-encoded fields, `indexed` ignored) that ARC-56 describes under the ARC-4
  profile (under `--contract-abi evm` the ARC-56 file lists no events); the entries
  below are about that form.
- ARC-28 event names keep a `$` (a Solidity identifier character): an event
  named `$Moved` logs the selector of `$Moved(uint256)` exactly, and
  `$Moved.selector` is that selector. Puya's emit cuts a name at a non-word
  character, so puya-sol logs such an event's record itself (the same
  selector-then-fields bytes), and ARC-56 `events` does not list it. Two events
  of one contract whose ARC-28 signatures coincide (overloads whose fields share
  ARC-4 types, such as `E(uint256)` beside `E(int256)`) are a compile error
  naming both; rename one or compile with `--events evm`. Method and parameter
  names keep their `$` as well (Puya warns that such a method name does not
  conform to ARC-4).
- Anonymous events log their ARC-4-encoded fields with no selector (an
  anonymous event without fields logs an empty record); ARC-56 `events` lists
  neither them nor parameterless events: Puya rejects an emit without fields, so it cannot describe one.
- Custom errors: the revert payload is the error's selector followed by an ARC-4-encoded body, not the EVM ABI
  body. In the EVM profile, and in the ARC-4 profile with
  `--evm-selectors`, the selector is solc's keccak selector; otherwise it is the first 4 bytes of SHA-512/256
  over solc's error signature (`E(uint256)`), the value `E.selector` has there. Decode the arguments with the
  ARC-4 types, or match on the selector only.
- ARC-56 struct names: a struct keeps its Solidity name. When several structs of the compiled sources share a
  name, each keeps its own definition: one has the short name and the others their qualified name (`L1.S`).
  The named results of an overloaded function are `f_<parameter tags>_Return` (`f_u64_Return`) instead of
  `fReturn`, so each overload has its own struct.
- EVM profile `calldata` parameters are validated as solc does: at entry only
  the head size and each parameter's offset and length (with `data + length *
  stride` inside the calldata); an element, a struct member or a nested tail
  when it is read; every reachable value when the whole value is used (a copy
  to memory or storage, `abi.encode`, `emit`, `this.f(x)`). Data the function
  never reads is never checked. Remaining differences: an index out of range,
  and a nested length too large to copy to memory, revert with an empty
  payload where solc panics (0x32, 0x41; see [Panic codes](#panic-codes)); a "negative" relative tail offset
  (2^255 and above, or one pointing before the enclosing data), which solc's
  signed comparisons accept, reverts; under `--codegen legacy` a calldata to
  memory copy of a value-type array validates (as via-IR does) where solc's
  legacy codegen copies it unchecked and cleans at use. The ARC-4 profile and
  its EVM calldata routes (`--evm-calldata-routes`) keep validating everything
  at entry. Types whose
  every value is valid (`bytes`, `string`, `uint256[]`, `bytes32[]`) are
  decoded at entry, which no input can tell apart.
- ABI coder v1 is not supported: under `--codegen legacy` with `pragma
  abicoder v1`, puya-sol validates entry arguments (methods, getter keys,
  constructor arguments), call return values and `abi.decode` like ABI coder
  v2, in both profiles: a dirty value (a `bool` other than 0/1, a `uint8`
  above 255) reverts and an out-of-range enum reverts at decode, where solc's
  v1 decoder cleans the value (an enum panics only when used). Via-IR is
  unaffected: solc uses v2 there too.
- A `[selector]`-only call (one application argument) dispatches like any
  other: a zero-argument function runs, a function with parameters fails on
  the missing body as the EVM reverts on short calldata; an unknown selector
  runs `fallback()`.
- Creation must be a NoOp application call; any other OnCompletion at
  creation is rejected.

## Panic codes

Only `assert` (`Panic(0x01)`) and a call through an invalid internal function
pointer (`Panic(0x51)`) log a `Panic(uint256)` payload before failing. Every
other check the compiler inserts fails with no revert payload, where solc's
code returns a panic code:

| Check | solc |
|---|---|
| checked arithmetic over- or underflow (including `-x` of the minimum signed value) | `0x11` |
| division or modulo by zero | `0x12` |
| enum conversion out of range | `0x21` |
| storage byte array with an invalid encoding | `0x22` |
| `pop` on an empty array | `0x31` |
| index out of bounds | `0x32` |
| memory allocation too large | `0x41` |

The call fails on the inputs where the EVM call reverts, except for the cases
listed in [Known limitations](../reference/known-limitations.md) (an unused checked
`uint64` operation, for example, does not fail); the revert data differs. A client that reads revert data through simulate sees an
empty payload instead of the code. `Error(string)` payloads (`require`,
`revert("...")`) are logged as on the EVM; custom errors are logged as described above.
`--revert-strings strip` drops them as solc's option does: string reasons
revert with no data, while custom errors and panics keep their payloads.
