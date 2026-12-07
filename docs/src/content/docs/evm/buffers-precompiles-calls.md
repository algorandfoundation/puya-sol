---
title: "Bounded buffers, precompiles and call results"
description: "Yul memory limits, `msg.value` units, the supported precompiles and return-data handling."
---

## In short

- Yul memory is bounded (`--evm-memory-slots`, 4096-byte pages); out-of-range accesses abort, and a single AVM byte value is limited to 4096 bytes.
- `msg.value` and `callvalue()` are microAlgos and only warn; `address.balance` needs `--allow-divergence address-balance-units`.
- Precompiles 1-8, BLS12-381 (0x0b-0x11) and P256VERIFY (0x100) are supported; Blake2f (9) and point evaluation (10) are compile errors, and modexp accepts only 32-byte operands.
- A precompile runs only when its address is a compile-time constant; a precompile address held in a variable fails the transaction.
- Yul `revert` with a constant length above 1024 bytes, and `logN` whose 32-byte topics plus constant data length exceed 1024 bytes, are compile errors.
- AVM cryptographic or inner-transaction failures abort the transaction instead of returning a catchable call failure.

## Details

Yul memory remains a bounded, scratch-backed address space, configured by
`--evm-memory-slots` (4096 bytes per page). Memory and calldata are separate;
equal offsets do not alias them. Word accesses check the full 32-byte extent,
and byte-range operations preserve partial tails and cross-page data. Operations
that materialize a single AVM byte value are limited to 4096 bytes, even when
the configured memory capacity is larger. Nonempty out-of-range accesses abort;
zero-length memory ranges ignore their unused offset. This is not an unbounded
EVM memory implementation or a redesign of Solidity's typed memory representation.

`msize()` tracks the arena's highest accessed end offset in 32-byte units,
starting at 96 for the initialized free-memory-pointer word. Empty ranges do
not expand it, and changing the pointer alone does not change it. Unused
`msize()` support emits no tracking code. ARC-4 arguments, return values and
the data of events (ARC-28 events, and EVM logs under `--contract-abi evm`) are
encoded without using Solidity memory, so `msize()` after them can differ from
what solc's code reports, whose ABI encoder writes into memory.

Yul `callvalue()` uses the same payment convention as `msg.value`: the `Amount`
of the preceding group transaction when it is a payment to this application,
otherwise zero, denominated in microAlgos. A payment to any other account does
not count, and non-payable functions accept it. Inside a self-call it is the
value the call sent. `msg.value` and `callvalue()` are microAlgos: an accepted
divergence that warns (`[allowed AVM adaptation: msg.value]`) without an
`--allow-divergence` opt-in, while `address.balance` requires
`address-balance-units`.

Yul `revert(p, n)` with a constant `n` above 1024 bytes is a compile error: the
AVM log that carries revert data is capped there. Shorter payloads and
runtime lengths within the cap travel intact.

Yul `log0` through `log4` accept constant or runtime payload lengths. Each emits
one AVM log containing the ordered 32-byte topics followed by the exact memory
range. AVM's cumulative log-byte/count limits apply, including ABI return logs;
constant individual logs larger than 1024 bytes are rejected at compilation.
These raw logs retain their existing byte format independently of native
ARC-28 event encoding.

Solidity and Yul precompile adapters share the byte-level implementation for
constant targets 1 through 8, BLS12-381 (EIP-2537, 0x0b–0x11, on the AVM's
`ec_*` ops) and P256VERIFY (EIP-7951, 0x100, on `ecdsa_verify Secp256r1`).
Blake2f (9) and the point evaluation precompile (10) are a compile error, never
an application call. A BLS12-381 input the EVM rejects (a wrong length, a
nonzero field-element pad, a coordinate at or above the modulus, a point off the
curve, or an MSM or pairing point outside the subgroup) fails the call with no
return data, as on the EVM: each is checked before the AVM op that would abort
on it. The input is one AVM value of at most 4096 bytes: up to 25 G1 or 14 G2
MSM points and 10 pairing pairs. P256VERIFY returns the 32-byte word 1 (`0x00…01`) for a
valid signature and empty bytes otherwise, as on the EVM.
Fixed-width cryptographic inputs are right-zero-padded or truncated as required;
BN254 pairing accepts complete 192-byte pairs within the buffer limit, including
the empty product. Both pairings (BN254 and BLS12-381) pass `ec_pairing_check`
the G2 points first: the AVM prices its second list in chunks the size of the
first group's points, so `BN254g2` charges 7,400 opcodes per two pairs (rounded
up) where `BN254g1` charges 14,800 per pair (BLS12-381: 10,000 per two pairs
against 20,000 per pair), for the same result. For a four-pair Groth16 check
the pairing costs 22,800 opcodes instead of 67,200.
Modexp (`0x05`, EIP-198) supports only 32-byte base,
exponent and modulus fields (a 192-byte input): any other operand length fails
an assert ("modexp precompile only supports 32-byte operands"), where the EVM
accepts operands of up to 1024 bytes each. 32-byte operands map directly onto
the AVM's 64-byte `b*`/`b%`; wider ones need multi-word arithmetic in TEAL.
This is rarely needed: the common callers (field inversions and square roots
in BN254/secp256k1 code, zk verifiers, `Math.modExp(uint256,…)`) use 32-byte
operands. Arbitrary lengths mainly serve RSA (OpenZeppelin `RSA.sol`,
`Math.modExp(bytes,…)`), whose calls fail that assert.
Unsupported target implementations, nonzero value sent to a
precompile, and unsupported operand layouts fail loudly. AVM cryptographic or
inner-transaction failures abort the transaction rather than yielding a catchable
EVM call failure: invalid input to bn254 add, mul and pairing (a point not on the
curve, a coordinate at or above the field modulus, a pairing input whose length is
not a multiple of 192) aborts, where the EVM call returns `false`. Invalid
ecrecover `v`/`r`/`s` ranges return empty bytes; other recovery failures can
still abort in the AVM intrinsic.
A typed interface call to a constant precompile address
(`Identity(address(4)).f()`, directly or through a constant) is a compile error:
precompiles have no ABI methods; use a low-level call.

A precompile runs only when the target address is a compile-time constant. A
target the compiler cannot resolve (an address in a variable or a parameter, a
Yul function called with different literal addresses) is always an application
call, and the AVM refuses to look up an application id of 255 or less: a
precompile address that reaches such a call fails the transaction (`unavailable
App N`, or `low App lookup N` when the transaction names it), where the EVM runs
the precompile. One run-time form is recognized: a Yul call whose address
operand is a comparison (`eq`, `lt`, `gt`, `slt`, `sgt`, `iszero`, as in
`staticcall(gas(), eq(signatureLength, 65), ...)`) runs precompile 1 when the
comparison is true and returns an empty successful result when it is false, as
a call to address 0 does on the EVM.

Yul calls keep the complete supported result in a separate return-data buffer
and copy only `min(output length, result length)` bytes into memory; the remaining
destination bytes are unchanged. Empty raw Yul application calls invoke
`receive()`/`fallback()`, including value-bearing calls, using the same transport
as high-level empty calls. Both precompile adapters replace the return-data
buffer, including when the result is empty.

External self-calls replace that buffer like any external call; genuine
internal calls do not. Fallback/receive handlers publish an explicit empty result when they return
nothing, so a handler's last event cannot be mistaken for return data.
Application result capture accepts only the `0x151f7c75`-prefixed return record;
unprefixed event logs are not return values, including for native ARC-4 void calls.
A function without results answers with an empty record too, so that its last
event (an anonymous one, or a Yul `logN`) cannot be taken for return data; an
explicit assembly `return` keeps its actual payload even if the Solidity
declaration has no return parameters. Native ARC-4 methods without results log
no record, as ARC-4 has it.

A Yul `return(p, s)` ends the whole call wherever it does on EVM: in internal,
private, free and internal library functions, modifiers, fallback/receive, a
public function that has a modifier (what the modifier has after `_` does not
run), and a public function reached by an internal call (including from
fallback/receive).
In the ARC-4 profile the bytes are decoded as the executing method's return values
(raw bytes for fallback/receive and EVM-calldata routes). A public library
function is its own call frame (a DELEGATECALL on EVM): a halt in its
assembly ends only the library call and the caller goes on. Without results the
returned bytes are dropped; with results the caller decodes them and reverts
when they are too short. A halt that would have to end the library call from
elsewhere is a compile error (see [the inline-Yul boundary](inline-yul-boundary.md)).
An unlinked library call shares its caller's memory, where EVM gives it empty
memory: assembly in it that reads or writes memory, or names a memory variable,
is a compile error too, marked `memory-safe` or not. A Yul `return` or `revert`
is such assembly, so unlinked the halt is a `stop`; `--link-library` gives the
library memory of its own, and there `return` ends the library's call. Only
`L.f()` from outside the library is such a call; a public library function
reached through a call by name inside the library runs in its caller's frame on
EVM as well.

External function pointers retain the compact application-id/selector layout.
Their full address is checked against the selected profile's application
namespace before compaction, including when decoding an EVM ABI function word
and when inline assembly assigns `f.address`: a word that names no
application reverts, where the EVM keeps any word. The address is the whole
word in the ARC-4 profile ([address words](address-words-arc4.md)) and its low
160 bits in the EVM profile.
The zero address is allowed as a pointer value but cannot be invoked. This
namespace restriction is an AVM policy, not an EVM address rule. Opaque pointer
ABI round trips still require `--evm-selectors` to retain the EVM selector. In
memory aggregates a pointer word is `address[20] ++ selector[4]`, with the ARC-4
route selector in bytes 24..28 under `--evm-selectors`, so stored pointers stay
callable; Yul sees address and selector in bytes 0..24, as on EVM.

Internal function pointers are small integer ids, assigned in the order the
functions' addresses are first taken, and dispatched through a per-signature
switch: the scheme solc's via-IR pipeline uses (the legacy pipeline stores the
code offset instead). Like solc's, the ids are fixed for one compilation and
change when the source changes, so an internal function pointer kept in
storage across an upgrade points at an arbitrary function. Solidity gives no
stability here either; none is added. Yul reads a pointer as its id and
assigns one from a word (`f := and(0xffff, sload(s))`), so a pointer stashed
in storage or transient storage round-trips; a word that names no function
(including one past 64 bits) reverts with `Panic(0x51)` when called, as via-IR
code does (the legacy pipeline fails on an invalid jump).
