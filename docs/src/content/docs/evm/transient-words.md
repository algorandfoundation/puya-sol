---
title: "Transient words and addresses"
description: "Transient storage as boxes, and how transient addresses are packed."
---

## In short

- Transient variables use solc's slots and packed offsets; any slot works: declared variables and slots computed in assembly, mapping-style slots included.
- Each nonzero transient word is a box, deleted when the call exits successfully; every call needs box references for the index and each word it touches, and the escrow needs their minimum balance while the call runs.
- In the ARC-4 profile a transient address takes a whole word (packing it beside other transient fields is a compile error); in the EVM profile it is 160 bits.
- A logic signature cannot use transient storage.

## Details

Transient declarations use solc's logical slots and packed offsets. Each
non-zero transient word is a box (`"t" ++ slot32`; absent reads as zero), and
an index box `"t"` lists the words the call created. Every successful exit
of the call deletes them (a delegate or self-call copy leaves them to its
caller); an index left by another call fails closed. Transient addresses
follow the [address width](address-width.md): in the ARC-4 profile a
transient address takes its whole word (packing one beside other transient
fields is a compile error); in the EVM profile it is 160 bits like any other
address.

Any slot works: declared variables and slots computed in assembly (keccak-derived, mapping-style slots
included; solc itself allows `transient` only on value types). Every call of
a program that uses transient storage (or delegates) needs a box reference
for the index, plus one per word it touches; the escrow needs the minimum
balance of the words while the call runs. A logic signature has no boxes and
cannot use transient storage.
