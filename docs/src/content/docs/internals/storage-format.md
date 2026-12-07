---
title: "Storage format"
description: "How Solidity storage is laid out on the AVM: solc's slots, stored as 32-byte words in page boxes."
---

This page describes how persistent Solidity storage is laid out on the AVM.
Storage has one model: solc's own storage layout, with every 256-bit EVM slot
number kept exactly and each 32-byte word stored in the page box its slot
names. Only immutables live in named global-state cells.

```mermaid
flowchart TD
    word["a storage word<br/>(solc slot number)"] --> imm{"immutable?"}
    imm -->|yes| global["global state cell"]
    imm -->|no| page["page box<br/>32-byte name: the slot with its low 6 bits cleared<br/>64 words"]
    page --> declared{"slot < 2^16?"}
    declared -->|yes| dense["declared page<br/>its words from word 0, grown to the highest written, kept"]
    declared -->|no| hashed["hashed page<br/>its stored range (a start byte, then the words), given back by zeros"]
```

The box holding a word is a function of its slot alone, so typed code, inline assembly (`sload`/`sstore`,
`.slot`), a linked library's storage references (the library ABI passes a reference as its flat slot) and a
delegate copy all reach the same box for a word. No program needs another model.

## Slot storage layout

- **Slot numbers.** State variables take solc's slots and byte offsets
  (`StorageLayout`), including `layout at` bases. Mapping entries and dynamic
  array, `bytes` and `string` data use solc's derivations, `keccak256(key . slot)`
  and `keccak256(slot)`. `--storage-hash sha256` derives them with SHA-256
  instead (cheaper per key, but slot numbers do not match solc's); it is
  refused for programs whose assembly computes storage slots or addresses a
  slot passed as a non-constant argument.
- **Pages.** A word at slot `s` lives in the box named by the 32 bytes of `s` with its low 6 bits cleared: a
  page of 64 words, at most 2 KiB, so one box reference (2 KiB of box I/O) always covers it. What a page holds
  follows from its slots:
  - **Declared pages** (slots below 2^16: declared variables, and whatever `layout at` keeps there) hold their
    words from word 0, grown to the highest written word, and keep them. A declared variable is often reset to
    zero (a flag, a counter), and releasing its page would move `address(this).balance` by the page's minimum
    balance on every reset.
  - **Hashed pages** (every other slot: mapping entries, dynamic array and `bytes` data, EIP-1967 roots) hold
    only their stored range, from the first word written: the words alone when the range starts at word 0
    (length 32·n), else a one-byte start (the range's first word, 0–63) and then the words (length 32·n + 1).
    The length's parity says which form a box has.
- **Reads** of a hashed page or a runtime slot take the whole box once; a constant declared slot reads its one
  word. A word that starts the range (a mapping value's lone word) is read at
  once; otherwise its position follows from the start byte. A word outside the range, or in an absent box,
  reads as zero.
- **Writes** inside the range replace the words in place (a lone word at once); above it, the box grows first.
  Below it, the box is rewritten whole: the new start byte, the words, the zero words up to the old start, then
  the stored words. A value narrower than its word (a `bool`, a `uint128`, an `address` under the EVM profile),
  alone in its word or beside others, reads the word and writes it back whole: the bytes outside the value keep
  what they held, as solc keeps them.
- **Zeros give storage back.** A zero written outside a range, or to an absent box, allocates nothing. In a
  hashed page, zero words that reach the range's end shrink it to the words below them (the whole box when they
  cover it all; a lone word's box at once), and a page left holding only zeros (a cleared mapping entry, a
  `delete`d struct, an emptied array page) is deleted. Its minimum balance (2,500 + 400 per name and content
  byte, in µALGO) returns to the application account. A zero inside a range stays stored.
- **A word written twice.** Where one block of a function writes a word twice with no call, branch,
  minimum-balance read or other access to that word's box between the two writes (a read of the word itself may
  take the first write's value without reading the box), the program stores only the later value, and the box ends
  as that write alone leaves it. Every stored value is the same; the box's length can differ from what the same
  two writes leave in two transactions. `s.d = 7; s.d = 0;` on a word above a hashed page's range leaves the box as it was, where two
  transactions leave the range grown to the word below `d`; and a declared page does not grow for a word that is
  zero when the block ends. The other way round, a zero and then a value written to the only non-zero word of a
  longer range keep the box, where two transactions delete it and make a box of one word. The application's
  minimum balance, and with it `address(this).balance`, follows the box.
- **Spans** go a page at a time: one box read, or one write, per page. A struct's value members move in
  runs of consecutive words (at most one word apart, a page at most), one span per run of two words or more; a
  copy into memory also takes the bytes and dynamic array head words with them. The data words of a `bytes` or
  `string` are read, written and cleared as spans, and the data slot is hashed only when a long form is involved.
  A span is stored whole: a zero word inside it stays stored; a span of zeros gives its words back. A `delete`
  zeroes a struct's words in runs too, after the regions of its dynamic members, and leaves a mapping member's root
  word alone as solc does; under `--codegen legacy` a packed word keeps the bytes no member owns.
- **Assembly.** `sload`/`sstore`, `.slot`/`.offset` (including a mapping's `.slot`) and storage-pointer
  rebinding use the same slot numbers as typed code; slot arithmetic wraps at 2^256 as on the EVM.
- **Immutables** are global-state cells named after the variable; a name declared by more than one base gets
  a distinct key. A global-state key is at most 64 bytes, so a longer name keeps its first 31 bytes, followed by
  `~` and the first 32 hex digits of the name's SHA-256.

Slot boxes are not declared app state, so ARC-56 lists only the global cells
(immutables and compiler keys), not storage maps. Every constructor, every
non-constant state initializer and any creation code that touches persistent
state runs in the deferred `__postInit` call, because boxes need the created
application.

## Access paths

Every word access calls one of the program's runtime helpers. Typed access to a hashed slot (a mapping entry, a
data region, one of those plus a constant below 2^64 or a uint64 index: a struct field or an array element,
through temporaries and through parameters every caller passes such a slot, or a constant slot at least 2^128
below 2^256, so that the members a parameter adds never wrap it into the declared slots) or to a constant slot
at or above 2^16 calls the hashed-page helpers directly with the slot's 32 bytes (`StorageAccessSpecializer`). A
constant declared slot names its page box and byte position outright. Any other slot (a runtime slot from
assembly, a declared array's runtime index) takes the generic entry (`__storage_read`/`__storage_write`, through
`__far_read`/`__far_write`): it reads the whole page box and finds the word from the box's length parity (odd: a
start byte precedes the words); on a write it tells a declared page from a hashed one by the slot (below 2^16 or
not).

Within one statement list the compiler keeps a block-local cache of page
words (`StorageWordCache`): a word read twice is read once, a word written
and then read takes the written value (fitted to the 32-byte word), and a word
overwritten before any read that could share its box is not written at all.
A word is identified by its slot expression, and only when that expression
holds one value for the whole call: a slot computed from memory or from state
(`keccak256(0x0c, 0x20)` in assembly) is never taken for another access's
word, and a write through it empties the cache. A write also drops every
cached word it is not proven distinct from. Any other subroutine call, box
operation, inner transaction or control flow empties the cache; constants are
read back rather than forwarded, since Puya would fold them into 32-byte pool
constants. Three shapes of generated code for which the cache would hand out a
wrong word (a once-evaluated slot used as a key after a variable it reads was
assigned, a value moved ahead of the evaluation it depends on, a once-evaluated
word access shared between blocks) are met by caching less where they occur; the
frontend produces none.

The slot hash (keccak or SHA-256) is the one choice a build makes in the storage format. A delegatable program
publishes it in bit 2 of its delegate box's needs byte; a DELEGATECALL to a target whose hash differs from the
caller's fails ("delegatecall target was built with a different --storage-hash"). Self-calls share the program and
are not checked.

## Copying and addressing limits

Fixed-array storage copies use solc's declared element types and layout. A copy
between two places in storage, of any size (`memory/EvmSlotCopy.cpp`), runs in
the order of solc's copy functions, so a source that shares words with its
destination (a pointer set in assembly, an element of a recursive struct) reads
what the copy has written so far, as on the EVM. Each type has one outlined
copy (a recursive type calls its own), which does nothing onto its own slot.
Structs copy member by member, a value member read and then written into its
bytes of the word, so struct copies retain unrelated padding bits; nested
dynamic contents are copied. An array first stores its new length and clears
the elements past it (with a packed array, the bytes of its last kept word past
the elements), then copies its elements from the first up. An array of values
moves a word at a time, the next source word read before the word before it is
written, each word keeping only its elements' bytes; one whose element type
differs from the destination's (`uint16[N] = uint8[N]`) converts each element
into the lanes of a word built from zero, reading a source word when the one
before it is used up. Long bytes data move a word at a time, the last keeping
only the value's bytes, and the slot word is written last; a short value is
read from its slot after the old data words are cleared. In the ARC-4 profile
an address keeps its whole 32-byte account. In the EVM profile an address is
solc's 160-bit field wherever it is stored: a read takes the low 20 bytes of
its word, a typed write keeps the 12 bytes above them, and a whole-array read
or copy of an address array takes each word's low 20 bytes and stores the word
with zeros above them, as solc's array copies do.

An assigned value whose type has a cyclic definition (a struct that holds an
array of itself) is stored as solc 0.8.39 stores it
(`EvmSlotLowering::assignFrom`). One outlined copy per pair of types does
nothing onto its own slot and asks at run time whether the destination holds
the source: one of the destination's own slots, or a slot in the data area of
an array below it that can hold a value of the source's type, with slots
compared as words that wrap at 2^256. A destination that holds its source (a
tree replaced by one of its own nodes) takes the source through a copy in
memory, and the free memory pointer is put back afterwards; any other
destination is copied in place, as above. The check covers an assignment, each
component of a tuple assignment, a state variable's initializer and, under
`--codegen legacy` only, a pushed value: solc's via-IR pipeline stores a pushed
value without it. The copy in memory stays above the free memory pointer, so a
program with such a copy does not take fresh memory to be zero.

A copy from memory, and a copy from storage into memory, whose value may exceed
one AVM value never becomes one: bytes and strings, dynamic arrays, and static
arrays or structs whose ARC-4 encoding is dynamic or over 4 KiB
(`memory/StorageMemoryCopy.cpp`, and `EvmSlotLowering::copyFrom` from a memory
source in `EvmSlotCopy.cpp`). Structs from memory copy member by member and
arrays of aggregates element by element, each type through one outlined copy.
Value arrays and bytes data from memory move a storage page (64 words) at a
time, one span write per run; narrow memory elements are packed into their
lanes, and the last word of a memory bytes value keeps only its bytes. The
destination's old tail is cleared. What fits one value keeps the direct read
and write.

Logical lengths and EVM element strides remain full-width solc facts. Sparse
element access does not require materializing the entire declared array.
Whole-value operations still have target limits: converting and widening
fixed-array copies of one value unroll at most 256 elements
(`types/Arc4ArrayWidening.cpp`), a storage-array copy of more than 2^64 − 1 elements reverts
(where solc panics 0x41; `memory/EvmSlotCopy.cpp`), slot-word fixed arrays unroll up to four
elements and otherwise use a counted loop, and pack at most 64 lanes into one word
(`storage/slot/EvmSlotLowering.h`, `EvmSlotValueLowering.cpp`), storage
traversals unroll only up to four elements and otherwise share a counted loop
(`storage/slot/SlotHandleAccess.cpp`), and values that are still materialized
whole (ABI arguments and results, events, internal call arguments and results,
a struct constructor's arguments, `push` of an aggregate) must fit AVM's 4 KiB
stack limit. These are implementation capacities, not Solidity layout limits.

The separate slot-to-value reader and value-to-slot writer impose no
64-element fixed-array limit: they check actual encoded size and loop over
larger bounded arrays. Fixed-array and struct deletion likewise use counted
loops over the full solc storage extent, subject to AVM runtime resources.
Dynamic materialization validates the complete storage length before narrowing
it and checks the encoded head against the 4 KiB value limit.
