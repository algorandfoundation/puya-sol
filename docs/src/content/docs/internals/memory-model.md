---
title: "Memory model"
description: "How Solidity memory is represented on the AVM: an arena of scratch slots, and when an object stays a stack value."
---

This page describes how Solidity memory is represented on the AVM. Memory
keeps solc's 32-byte word layout (scalars, length words and pointer words) in
an arena of AVM scratch slots, addressed by uint64 byte offsets. An object is
promoted to a stack value instead only when nothing writes its contents and
size, alias and memory-observation analysis proves that no program can tell
the difference.

## The arena

Every application call of a program that uses EVM memory zeroes the top scratch slots `256-N..255`
(`ScratchLayout`: 4096-byte pages, 5 by default, `--evm-memory-slots` up to 234) and writes `0x80`
into the free-memory pointer word at byte `0x40`. A program that never touches memory reserves and
initializes none of them. A logic signature reserves all of them and initializes them by the same rule,
at the start of its entry function's program. A memory pointer is a uint64
byte offset; a word access computes the page's slot as `256 - N + offset / 4096`
and the sub-offset as the remainder, then uses `extract3` / `replace3` on that
page. An offset past the last page addresses slot 256, which faults, so accesses
carry no end-of-memory check. A word access at a non-constant offset calls
`__puyasol_memory_read_word` / `__puyasol_memory_write_word`, or their `_unaligned_word` variants for Yul
offsets and byte cursors when typed fields are aligned; byte ranges call `__puyasol_memory_read_range` /
`__puyasol_memory_write_range`. A word access at a constant offset is inline.

```mermaid
flowchart LR
    subgraph scratch["AVM scratch slots"]
        direction LR
        fixed["0..21<br/>call results, msize,<br/>delegate context, frames,<br/>group scratch, transient flag"]
        free["free for Puya"]
        mem["256-N..255<br/>EVM memory pages<br/>(4 KiB each)"]
    end
    ptr["memory pointer<br/>(uint64 byte offset)"] -->|"slot 256-N + offset / 4096<br/>byte offset % 4096"| mem
```

```mermaid
flowchart TD
    obj["a memory object<br/>(array, bytes, string, struct)"] --> obs{"can a program observe<br/>its memory address?<br/>(Yul layout access, raw scratch,<br/>forged pointers)"}
    obs -->|yes| arena["stays in the arena<br/>solc's word geometry"]
    obs -->|no| written{"are its contents<br/>written?"}
    written -->|yes| arena
    written -->|no| alias{"size known and<br/>aliasing proven safe?"}
    alias -->|no| arena
    alias -->|yes| stack["promoted to a stack value<br/>(ARC-4 or native bytes)"]
```

## Geometry: `MemoryLayout`

Memory objects use solc's geometry: 32-byte scalars, length words and pointer
words. `src/builder/memory/MemoryLayout.h` names the word width and delegates
strides, member offsets and head sizes to solc (`memoryStride`,
`memoryOffsetOfMember`, `memoryDataSize`). Reference-typed members and elements
are pointer words, because `a[i] = s` must alias `s`; `bytes` and `string` keep
a 32-byte length word with the payload at `+32`.

Placement and geometry are independent. Objects go into scratch unless size,
alias and memory-observation analysis proves that a stack value preserves
behavior. `MemoryRepresentationPlan` records each covered declaration's decision
before emission and checks agreement across sharing edges and indirect-call
targets. Missing decisions retain scratch representation. Parameters, locals
and returns consume this plan; local and return defaults share the same
initialization path, including allocation effects retained after promotion.
`--no-memory-promotion` disables promotion through the same lowering pipeline,
including unnamed objects, for differential validation.
In the ARC-4 profile an address word holds the whole 32-byte
account, in memory and in ABI words alike (Yul `mload` reads the account, not a
160-bit address; see [address words](../evm/address-words-arc4.md)). In the EVM
profile an address is its 160-bit value everywhere inside the program.

Access sites are calls, not inline arithmetic. One shared subroutine per
program reads a length or pointer word; one per scalar encoding loads a
value and one per (encoding, carrier) stores it; one per (stride, header)
turns a dynamic array's base and index into the checked element offset. Word
helpers handle page crossings unless the program's typed fields are known to be 32-byte aligned (see
`hasRawMemoryAccess` below), even when no Yul observes the layout; an access at a constant offset can still
specialize its operations.

Native `Scratch` access prevents stack promotion in connected call contexts.
Dead assembly utilities do not affect placement.
Placement is decided separately for each emitted program (with `--creation-runtime-separation`, or for a
delegatable contract, the runtime program is decided on its own). Its reachable
library/free functions, mapped types and generated helpers use that program's
memory policy; unrelated programs cannot enable tracking or disable promotion.

## Allocation

`EvmMemoryAccess::emitMemoryAlloc` calls one shared allocator: it binds the
base and advances the free-memory pointer by the size rounded to a word. Every allocation checks that its complete rounded extent fits
the arena; in a program with raw memory writes the free-memory pointer's upper bytes are checked before
narrowing to uint64. Static sizes beyond the modeled memory are also rejected at compile
time. `emitBytesArenaAlloc` builds on it and adds the length word. Puya may
inline a single allocation site; repeated sites share the routine.

Reachable raw memory observers retain every memory object in connected call
contexts, including callers, callees and modifiers.
Constructor bodies and initializer helpers share the same creation context.
Self-calls run in a copy of the program with its own memory, as on EVM.
Independent functions can still promote individual objects to stack values
when size and alias proofs permit it. Shared helpers conservatively connect
their callers; there is no per-entry specialization.
Shared allocation helpers use their emitted program's observation facts.
A Yul block observes the
layout (`SolcFacts::YulAnalysis::observesMemoryLayout`, over solc's
`SemanticInformation::readWriteOperations`) when a memory builtin's offset is
not a literal range inside the scratch words `[0, 0x40)`: so `mload(0x40)`, `msize`, a
memory builtin without an instruction, an unknown length beside a literal
offset, an offset derived from a memory object's pointer, and any offset of unknown provenance (a value-typed
parameter used as an address, a word loaded from memory, a loop cursor, an index built with `mul`). Yul that only
hashes or reverts through the scratch words, or touches no memory, observes nothing. A block that names a memory
aggregate is treated as observing whatever offsets it uses, because the pointer value Yul sees must be solc's.

- With reachable raw-memory observation, allocation uses solc's geometry
  without page fitting and retains every object's contents and allocation.
- Otherwise small arena objects may be placed to avoid page crossings, and
  proven value-only locals/returns need no allocation.

Separate reachable-assembly facts control further optimizations.
`hasRawOrTemporaryMemoryWrites` covers Yul writes outside the scratch words `[0, 0x40)`, native `Scratch`
stores, memory-reference rebindings, and runtime ABI signature temporaries. Without these writes, and without
`msize()` tracking, the preamble-zeroed arena stays pristine above the allocation pointer: fresh defaults need
no zero stores and the allocator omits its check of the free-memory pointer's upper bytes.
`hasRawMemoryAccess` also includes Yul and native `Scratch` reads. Word helpers assume 32-byte alignment when
no reachable allocation advances the free-memory pointer by a non-word size (under legacy codegen, every
memory encoding but `abi.encode` does) and either nothing accesses memory raw, or the raw access only reads,
no Yul word sits at a non-literal offset and no memory ABI encoding is reachable. A `memory-safe` annotation
does not establish either proof; the analysis uses actual Yul effects.

Blob-backed named returns allocate their solc-layout head at entry. Solc's
checked constant evaluator recognizes literal lengths, named constants and
constant arithmetic. Allocations whose value encoding may exceed 4096 bytes
stay in the arena, including large literal allocations. A
unique, bounded allocation that nothing writes may remain a value when raw memory is unobservable. The bound is the
value's ARC-4 encoding: `new T[](n)` uses the same element size as its own capacity check (reference
elements included), and struct constructors and inline arrays add up their fresh parts (string
literals, bounded allocations). A string literal has its own size, and a constant is its initializer
wherever it is read: one over 4,096 bytes is created in the arena, written in pieces of at most 4,096 bytes. An
aggregate whose dynamically sized child is assigned later
(`g[0] = new uint256[](100)`, `s.name = ...`, also through an alias or a parameter) has no static
bound and stays in the arena.

One rule decides it on both sides (`mayExceedOneValue`, `analysis/MemoryRepresentation.cpp`): an allocation, a
construction or an encoding without a static bound, and a copy of a storage aggregate that may not fit, looked
at through parentheses, conversions between reference types and conditionals. The analysis holds by reference
whatever such an object is bound to, and the lowering creates the object in the arena wherever the expression
stands: as an initializer or an argument, as a modifier's argument, a branch of a conditional, a component of a
tuple, an argument of a struct constructor, the base of `.length` or of an index. `MemoryOperand::buildMemoryReference`
is the one way a consumer gets a memory operand as a reference. The function that copies a value into memory
(`spillEvmMemoryValue`) cannot be called without a statement of why the value fits one AVM value (`OneValue`): for a
value built from an expression the rule flags, the compiler stops with an internal error instead of emitting a
program that fails above 127 elements.

Fresh bytes and scalar arrays/structs clear their actual byte extent when Yul
may have dirtied free memory. A shared zeroing routine processes at most 4096
bytes per iteration; reference fields are initialized separately. Legacy solc
(`--codegen legacy`) clears the bytes payload, while via-IR (the default) also
clears its word padding. Bytes allocations reserve a complete padded payload.
Byte-array element access reads one byte, including at page and arena edges.

Bytes and strings share their physical memory reader and allocation/write
helper. A freshly evaluated bytes/string expression may supply its immediate
value consumer directly after the arena allocation and stores have completed.
Existing references and values returned by reference still read their current
arena contents; this optimization does not cache values across mutations.

## Representation

What solc puts in memory lives in memory: the arena is the default for memory
arrays, bytes, strings and structs. A variable is taken out of it, to be a
stack value of its own (an ARC-4 carrier or native bytes), only when the
analysis proves that nothing can tell the difference; a variable it has no
proof for stays in memory. Arena pointers are uint64 locals
(`~blobagg_off_<id>`). `analysis/MemoryRepresentation.cpp` computes the
placement once per emitted program, keyed by solc declaration identity, and
keeps for each variable held in memory the rules that hold it there:
`--log-level debug` prints, per program, the number of its memory variables
and of those held in memory, and a line per variable held in memory with its
rules. Reachable raw memory observation
keeps every aggregate in connected call contexts in scratch. A write to an object's
contents keeps it in the arena, even if the object has one owner. A read-only
object is eligible for a stack value while it has one owner, and that is decided
from what every memory reference of the program is used for
(`ReferenceUses`). The uses that leave an object with one owner are a closed
list:

- reading or writing through it (`x.a`, `x[i] = v`, `delete x.f`);
- lending it: an argument of an internal call, of a modifier or of a base
  constructor, also the value a function attached to its type is called on;
- returning a local or a parameter as the function's result, and binding a
  call's result (`T memory x = make();`, `return make();`);
- copying it out: an external call, an ABI encoding, a hash, an event or an
  error, an assignment to storage, a conversion to a value type, the unnamed
  result of a function that is only reached externally;
- deleting or dropping it.

Lending, returning and binding a result are handovers: the two declarations
take one representation. Any other use gives the object a second lasting
name, and every declaration involved is held in the arena:

- binding it to another variable (`T memory l = x;`, `l = pick ? x : y;`,
  a tuple at any depth);
- storing it into a member or an element of another object, also one reached
  through a call's result (`same(h).p = y`);
- a struct constructor or an inline array that holds it and is itself bound
  or stored;
- a use that is none of the above.

Parentheses, tuples, conditionals, casts between `bytes` and `string`,
inline arrays and struct constructors pass their operands on to whatever
uses the whole expression. An object an expression has just built (a
constructor of values, `new`, an external call's result, an ABI decoding, a
copy from storage or calldata) has no name yet and decides nothing.

The analysis also tracks when a consumer reads an operand. A late read keeps the
variable in the arena if it can be rebound. A write to the referenced object's
contents already keeps that object in the arena. The relevant uses include

- what a memory operand refers to, a variable included, when another operand of the same consumer runs code
  (a call, an assignment, an increment, a decrement, a `delete`): the arguments of a call (also a struct
  constructor, `new`, an event or an error) and the components of a tuple or an inline array. solc takes the
  operand's reference where it is evaluated and reads the object when the consumer runs, after the other
  operand: `c.f(S(a, a[0] = 5))` passes `a` with its element 5;
- what the right side of an assignment refers to, when the left side runs code. solc takes the right side's
  reference, runs the left side, then stores the object as it is by then: `orders[assignId(o)] = o` stores the `o`
  that `assignId` wrote, and `ps[(p = P(3, 4)).a] = p` stores the object `p` referred to before. The store reads
  an object held in memory where it stores it;
- what the base of an element access refers to, when the index runs code. solc takes the base's reference, runs
  the index, then reads or writes the object: `a[(a[5] = 7) - 2]` reads 7, `(c ? a : b)[(a[1] = 5) - 4]` reads the
  5 the index wrote when `c` holds, and a base variable the index assigns (`a[(a = b).length - 1]`) still gives
  the object it referred to;
- a declaration that is written through and takes part in a handover is held
  in the arena, with everything it is handed over to: a parameter the callee
  writes and its argument share one arena object (there is no value
  write-back), and a local or a parameter that is written and returned is
  one object with what its caller binds;
- the same variable in two argument positions of one call;
- allocations without a proven, bounded value encoding, wherever they flow:
  bound, returned or passed. A value holds at most one AVM value; larger
  objects require the arena;
- parameters that are both mutated and rebound in their callee (`p.x = 7;
  p = S(9); p.x = 11;`), even without an internal caller: a value could not
  express the caller's object surviving the rebind;
- a modifier's own memory parameter: the lowering binds it to a pointer local of its own, spilling an
  argument held as a value into a fresh arena object;
- calls through internal function pointers, which reach every ordinary
  function of the pointer's signature (program-wide, the set the dispatcher is
  built over); those candidates form a dispatch group that agrees on every
  parameter and return convention, and the dispatcher takes its memory-return
  convention from that agreement. Only a pointer type that no function matches holds the memory
  parameters and results of every ordinary function in the arena;
- every memory aggregate a Yul block names, including bytes and strings.
  A native `Scratch` access retains every object across connected frames, whatever slot it names; Yul that
  only accesses the scratch words `[0, 0x40)` retains nothing.

A write whose path does not start at a variable reaches its object through
an unnamed reference: a conditional, a cast, an inline array or a call's
result anywhere down the path (`(pick ? ys : xs)[0].a = 1`,
`bytes(s)[0] = c`). A value copy of what such a path selects would take the
write and be dropped, so everything the path can refer to is held in the
arena.

### When there is no rule

A memory reference used in a way that is not on the list has no owner the
analysis can vouch for. A program with one is built without memory promotion,
as with `--no-memory-promotion`: every object of it is in memory, and the
compiler says `memory promotion is off for this program`, naming the
reference. The program is larger; no object of it is a private copy of a
shared one. No valid source is known to have such a reference: the list
covers every place solc's syntax tree puts a memory reference today.

A variable is also held in memory when a place that names it is not among
the uses the analysis followed to their consumer: every identifier of a
memory variable in the program's bodies is checked against the ones the walk
of the uses reached. No program of the size corpora has such a place.

The same holds for when an operand is read. The expressions that read their
operands once all of them ran (a call, a tuple or an inline array, an
assignment, an element access) each have a rule above that says which
operands other code of the expression can run after. An expression of any
other kind with several operands is taken to read each of them late. If another
operand may run code, the late-read rule keeps a reference variable in memory
when that variable can be rebound. Only the conditional is exempt (its condition runs
before the branch it hands on). In solc 0.8.39 the other kinds with several
operands are the binary operation and the options of a call, whose operands
are no memory references: the default holds no variable in the size corpora.

The finished plan is checked for what the lowering relies on: declarations
that hand an object over hold it the same way, and so do the candidates of
an indirect call. Those checks find a rule that leaves the plan inconsistent.
A use the walk reaches and reads wrongly, or a rule that takes a late read
for an early one, is found only by a run against solc: that is how the wrong
results of this analysis have come about.
`tests/solidity-semantic-tests/tests/puyasolRegression/test_memory_use_rules.py` pins the list: one
function per use, and how its parameters and result are held.
`test_stored_after_left_side.py` runs every kind of assignment to storage
whose left side writes or re-points what the right side refers to.
`test_index_runs_before_access.py` runs element accesses whose index writes
or re-points the base: a variable, a member or an element of one, and a base
that is no variable (a conditional, an inline array, a struct built in
place).
`test_memory_use_cases.py` runs one small program per rule whose result no
other test depends on (assembly after the body, a struct built and consumed
in one expression, an assignment used as a value, a part of what a
conditional selects, a base constructor's argument, the candidates of an
indirect call) against solc's values.

Calls to public library functions share nothing: they are delegatecalls whose
arguments and results are ABI copies, whichever way the backend reaches them.
Internal library functions share like any internal call. Wherever Solidity
copies (calldata or storage into a memory parameter, and every ABI boundary:
`this.f`, external function pointers, public library calls), a value-backed
argument is passed as an explicit AWST `Copy`, so Puya's mutable-argument
write-back cannot reach the caller's variable.

Argument/parameter edges propagate the arena representation in both
directions, including read-only callees. Reading the length of a large arena
object does not materialize it into a 4096-byte stack value.

`bytes.concat` and `string.concat` evaluate their arguments first, retaining
memory references, then copy the live contents into a fresh arena object.
This preserves mutations made by later arguments. Inputs and results can exceed
4096 bytes, including discarded temporaries and internal reference returns.
Concatenation follows solc's allocation order: legacy advances FMP by the exact
byte extent; via-IR rounds the allocation size to 32 bytes. Subsequent word
accesses therefore cannot assume that every legacy allocation is aligned.
Dynamic concatenation operands clear 32 bytes immediately after their payload;
fixed bytes clear the remaining bytes of their encoded word. This padding does
not change the payload length. Its contents are observable through assembly,
so the writes follow solc even when they extend beyond the allocation's final
rounded word. Cleanup uses a fixed-width word writer that explicitly handles
unaligned offsets: a payload end can straddle a scratch page even when the
allocation itself is aligned. It shares the normal word helper when that
helper already handles unaligned offsets.

Arena-to-arena copies, including Yul `mcopy`, use bounded chunks and choose the
copy direction to preserve overlapping ranges. They move at most 4,096 bytes per chunk, each read and
written as its own range; a range past the last page faults at slot 256, so there is no separate capacity
check. A zero-length `mcopy` does not dereference or narrow its
offsets, even when they exceed uint64.

A returned parameter and the result are a handover like any other: the caller
then has two names for the argument's object, the argument and what it binds
the result to, and they are held in the arena when something writes through
one of them. Without a write a copy cannot be told from the object, and both
stay values. An unnamed result of a
function that is only reached externally is the copy the ABI encoder makes,
taken at the `return` statement, and keeps the value protocol. solc binds a
memory result to the returned reference and reads it when the function exits,
so the copy taken at the `return` is exact only while nothing writes the
returned object afterwards. Only a modifier that runs code after its
placeholder runs there. Under such a modifier an unnamed result is one more
name of the returned object, like a named result, and is read at the exit,
unless nothing in the program can write that object: no declaration it is
handed over from or to is written through or has a second name. Then it stays
the copy, and the function compiles as it does without the modifier's trailing
code. Assembly needs no case of its own here: a function connected by calls to
a block that names a memory object or observes the layout holds its
parameters, results and locals in the arena, the result included. If a
modifier can run the body more than once (several placeholders, or one in a
loop), every memory parameter and result of the function is a reference,
whatever the runs do: the runs share the objects their parameters and results
refer to, and a value handed from one link of the modifier chain to the next
would give each run a copy. A call whose results
are forwarded (`return f();`) hands each over in the callee's form, and each is
read or spilled into the form this function's result has.

These facts include named assembly references and are the single declaration
source of pointer-backing, alongside the representation size rule for objects
above one AVM value; a mutating callee does not return its parameters' final
values. Pointer-backed
parameters travel as uint64 offsets, pointer-backed internal returns return
offsets, callers bind existing references and spill fresh values, and value
consumers materialize. The deployed constructor's pointer-backed memory parameters arrive as decoded values
and are spilled into the arena before state-variable initializers and base-constructor arguments run, as solc
copies them first; a base constructor's, before its body. A base constructor's memory argument is shared with
it as an internal call's is: when the parameter is pointer-backed or its type cannot be one AVM value, the
argument is built in the arena and bound by its offset. A captured parameter anybody
mutates is pointer-backed by the analysis, and a modifier's own memory parameter always binds its own pointer, so an
unshared capture simply receives the value.

The frame of a function or constructor body holds each parameter in one of
four forms: calldata coordinates (a calldata parameter of a function that
holds its calldata as coordinates), the still-encoded wire argument (a
parameter decoded at an ABI entry), a memory offset (a pointer-backed
parameter), or the argument that is its value. `parameterHolding` is the one
list of these, and two rules ask it. A body that re-assigns a parameter held
as one ARC-4 array or struct value reads it through a local of its own, because
Puya returns such a parameter to the caller as the body left it.

A function with modifiers is a chain of subroutines: the entry, one link per
modifier, and the body. The entry decodes the ABI arguments once and every
layer takes the decoded values, so no layer holds a wire argument, and an
assignment in any layer (the body, or a modifier's argument such as
`m(x = y)`) is an assignment to that layer's own argument, which it passes to
the layers below. What the layers above see afterwards differs between solc's
pipelines, and the chain follows each:

- Under via-IR every layer is a function of its own that takes the
  parameters by value: an assignment stays in the layer that made it and the
  layers below.
- Under `--codegen legacy` the function and its modifiers are one frame. That
  is observable only when a modifier can run the body more than once, and
  then every layer hands every named parameter back to the layer above it,
  whatever assigns it. A fallback sets the coordinates of its calldata
  parameter itself; when it re-points the parameter, the chain's entry sets
  them once and every layer is handed them like any other parameter.

Puya copies a mutable argument that the callee re-assigned back into the
variable it was passed from, which is never what a re-assignment means in
Solidity. A memory parameter that a modifier's argument assigns is therefore
pointer-backed (an offset is not copied back). A calldata array or struct held
as a value is passed to the layer below as a copy wherever that layer can
re-assign it: when a modifier's argument assigns it, and under legacy
whenever parameters are handed back. The function's own frame takes back the
results only, so nothing a layer does to a parameter reaches the function's
caller.

Internal function pointers are uint64 dispatch IDs and occupy a memory word.
A root passed twice to one call is pointer-backed, and the callee receives two
offsets to the same object.

Scalar arrays whose memory elements match their ARC-4 encoding use one range
copy in each direction: full-width integers and `bytes32`. Narrow scalars,
bools, enums and reference elements retain their element codecs. Materializing a
dynamic array includes its two-byte ARC-4 header in the 4096-byte limit.
Typed scalar and indexing helpers use Puya's selective inlining; the larger
aggregate codecs and shared word/range access routines stay outlined.
Encoding keys preserve signedness, width and enum bounds while sharing
compatible nominal structs, contracts and function signatures. Aggregate
helpers transport raw encoding bytes so callers retain their own nominal type.
The compiler does not cache page coordinates explicitly; the backend applies
its normal expression optimization.

## Storage to memory copies

A storage array or bytes/string read by a value consumer (an ABI return,
`abi.encode`, an event, a promoted value local) is read straight into that
value; a return can never exceed one value or log anyway. A copy that must be
a memory reference (an arena local, an argument to a pointer parameter, an
assignment into a memory aggregate, an internal reference return) streams into
a fresh arena object (`memory/StorageMemoryCopy.cpp`), so its only bound is the
arena: storage is read a page (at most 64 words, 2 KB) at a time, full words
and long bytes/string data go out with one range write per page, packed
scalars expand each storage word into its memory words, structs of scalars are
built from the page into one allocation holding every element, and other
elements (nested arrays, bytes, structs with references) copy one by one
through the same helpers. One helper serves each array shape and element
width, reading the words a page at a time through the span reader
(`__storage_read_span`). Promotion treats a storage copy as
an allocation: dynamic arrays, bytes/string and static arrays over 4 KB live in
the arena, smaller static arrays may stay values, and dynamic results of
functions that no internal call reaches stay on the direct read.

### When the copy is taken

A storage reference names its slot where it is evaluated: `m[k]` is the slot that `k` selects at that moment.
Its contents are copied where solc's code generator converts the operand, and that can be after the other
operands of the construct ran, so an operand that writes that storage is seen by the copy:

| construct | `--codegen legacy` | via-IR |
|---|---|---|
| arguments of a struct constructor or an internal call | as each argument is evaluated | after every argument ran |
| the value an internal function attached to a type is called on (`x.f(...)`) | where it is evaluated (after the arguments) | at the member access, before the arguments |
| the value a public library function is called on | at the member access, before the arguments | at the member access, before the arguments |
| components of a `return` or of a tuple assignment or declaration; arguments of an ABI encoding, `bytes.concat` or an external call | after all of them ran | after all of them ran |
| arguments of a modifier | as each argument is evaluated | as each argument is evaluated |
| the source of an assignment to a memory destination | as it is evaluated | after the destination's index ran |
| a storage aggregate assigned to a storage destination | after the destination's index ran | after the destination's index ran |
| components of an inline array | one by one | one by one |

Where the copy waits, the builder holds the slot, pinned, and copies after the other operands
(`ResolvedOperand::heldSlot`); the rule is the same whether the consumer is built as a value or in the
arena. `test_storage_operand_copies.py` covers every row but the public library function's, with a state
variable, `m[k]`, a storage pointer and a conditional between storage references as the source, and solc's
values per pipeline; `test_bound_library_receiver.py` covers that row, with the library inlined and linked.

## Boundaries

ARC-4 and EVM-calldata entry copy their arguments, public returns materialize,
storage-to-memory and calldata-to-memory conversions allocate fresh objects,
external and public-library calls transport encoded data.

Fallback dispatch uses the declared return plan and materializes arena-backed
bytes before publishing returndata.
Internal returns normalize numeric carriers even when ABI encoding is disabled;
this also applies to scalar components beside memory references in a tuple.

A function whose Yul reads its calldata parameters gets its calldata frame
from the transaction body when the router calls it. A self-call
(`this.f(memoryArgs)`) is a real call through a copy, so its frame is its own
call's arguments.

## Remaining limits

solc's geometry governs objects that remain in memory; it does not forbid
proven stack promotion. Raw memory observation retains all objects across
connected frames, so promoting a value cannot make an object disappear from an
assembly walk.

Internal `abi.encode`, `abi.encodePacked`, `abi.encodeCall`,
`abi.encodeWithSelector` and `abi.encodeWithSignature` normally produce arena
references. They write head/tail fields, array elements and byte payloads directly into
scratch, and share their packed encoder with concatenation. Source memory
objects remain references until all arguments have executed. A bounded native
array can therefore expand beyond 4096 bytes during encoding, and a memory
bytes operand larger than 4096 bytes need not be materialized. Internal returns,
length/index queries and discarded encodings retain the reference path.
Selectors, byte padding and FMP updates follow the selected solc code generator.
Arrays of `uint256`, `int256` and `bytes32` can copy their byte-identical word
body directly, including in `abi.encodePacked`. Scratch sources use page-sized
chunks when the emitted program has no reachable raw writer or forged reference;
other memory arrays retain element encoding and cleanup. This preserves solc's
forward-copy behavior for forged overlaps and the observed `msize()` extent.
All encoding forms can instead use a value when their complete output is
proven to fit 4096 bytes and the call context has no raw memory observer.
The proof covers scalar types, static arrays/structs and string literals,
including selector and ABI head/tail overhead. Mutable dynamic inputs remain
on the streaming path. Alias and reference-return requirements can still
require spilling a bounded result.

For an immediate value consumer in an observed context, scalar/literal
encodings can reuse the bytes they write instead of reading them back.
Allocation, padding and scratch writes remain observable. This forwarding is
disabled when a connected raw writer could forge pointers and make the output
overlap its own header or free-memory pointer.

Assembly memory operations always access scratch. A Yul `return` ends the
frame of the function that holds it only when no internal call of the program
reaches that function: the frame is then the function's own route (ARC-4
profile) or a public library function's call, and it hands the returned bytes
back as its results. Such a function keeps the value return protocol, while its
named memory return variables keep their ordinary memory identity throughout
the body. Every other function returns a memory result by reference, whether or
not it holds or can reach a Yul `return`, a `stop` or a `selfdestruct`: there
the halt ends the whole call, and what the caller binds the result to is the
object the function returned (`b = same(a); b[0] = 7;` writes `a[0]`). Which
functions an internal call reaches is read from the contract's own solc call
graphs, so another contract compiled with it changes nothing.

The configured arena is finite: 20 KiB by default, up to 936 KiB (234 pages). A
static allocation that cannot fit it is rejected at compile time
(`test_memory_size_facts.py`: 32,752 booleans fit a 4,096-byte ARC-4 value, but
word geometry would need 1,048,096 arena bytes). The
ceiling reserves slots 0..21 (call results, msize, delegate context, the
constructing flag, re-entry frames, ten group-scratch slots, the transient
flag); memory takes the top slots. More pages consume initialization budget
and leave fewer backend scratch slots (`types/ScratchLayout.h`).

Hashing (including runtime signature hashes), decoding, external transport and
other consumers that require one AVM byte value retain their individual bounds.
A public library function owns a copy of each memory argument, and its caller an object of its own for each
memory result (solc reaches it by DELEGATECALL, and the caller decodes the return data). Lowered in place, the
parameter is held by reference and the copy is made memory to memory, whatever the size, unless every argument
that reaches it is known to be one AVM value (a variable held as a value, a literal, a fresh object with a
bound, calldata, storage whose copy fits): then the parameter is a value. An argument with reference parts that
may not fit one value (an array of arrays, a struct with an array member) is copied part by part, each nested
object on its own. A fresh object is the callee's own copy only when it holds no pointer (an allocation of
values, an encoding): the members of a struct constructor and the elements of an inline array are the caller's
objects, so such an argument is copied too.
A memory result that may not fit one value (over 4,096 bytes, or of a size known only at run
time) and that the function holds by reference is held by reference by its caller too: every result but one is
copied the same way, which undoes any sharing between the results or inside one (`return (a, a)` gives two
arrays), and the one left is the first without reference parts. An unnamed result that returns an object the
function holds by reference (`return b;`) is that object, not the copy taken at the return in one value. A
result the function holds as a value (a literal, a constant, a small fresh object) fits one value and comes back
as that value. The callee's objects and the copies are in the program's memory together, so such a call needs more of
it than the caller holds on EVM (`--evm-memory-slots`). Assembly that reads or writes memory, or names a memory
variable, inside an unlinked public library call is refused: it would see the caller's memory instead of an
empty frame ([inline Yul boundary](../evm/inline-yul-boundary.md)). `--link-library` gives the library memory
of its own.
Native calldata/storage materialization is bounded. Large internal ABI
output does not remove those limits.

Yul `msize()` reports the highest accessed end offset, rounded up to 32 bytes.
It starts at 96 after initialization of the free-memory-pointer word. Reads,
writes, copies, hashes, raw logs and precompile input/output windows expand it;
zero-length ranges do not. Assigning a larger value to the free memory pointer
does not itself expand memory. Physical scratch-page initialization does not
count as a logical memory access.

Tracking is enabled only when the emitted program contains a reachable `msize()`.
Otherwise the compiler emits no counter initialization, reservation or updates.
One shared helper maintains the counter in its own scratch slot (reserved only
when used); maximum memory capacity remains unchanged. Internal calls share the
counter with the existing shared arena.

The result describes this compiler's modeled arena. Native ARC-4 call transport
and ARC-28 event encoding have different temporary buffers from solc's EVM
lowering. For example, a scalar native event does not create solc's temporary
EVM event buffer. Consequently `msize()` after these native operations can
differ from a solc EVM execution. See [EVM divergences](../evm/index.md).

## Correctness guarantees

- Bytes/string pointer comparisons preserve identity, including aliases and
  distinct allocations.
- Read-only internal calls borrow large arena arguments without a stack copy.
- Single named returns and individual tuple return positions preserve sharing,
  including implicit named tuples, forwarded tuples and mixed scalar/reference
  results.
- Allocation checks cover the entire rounded extent and reject high bits of a
  forged free-memory pointer before narrowing.
- New byte payloads clear dirty memory, with the selected solc backend's padding
  behavior.
- Byte-array reads and compound writes work at page and arena boundaries.
- Fallback results materialize at the router boundary, and numeric return
  carriers remain valid when memory parameters/results introduce an internal
  wrapper. Signed scalar and mixed tuple returns use the same conversions.
- Reachable raw memory observers retain dynamic neighbours, caller/callee
  objects, unused allocations and memory-valued temporaries.
  Without observers, proven bounded values can stay on the stack.

## Size-related design

- One canonical reference graph and a work list drive propagation; consumers
  use one set of pointer facts, with no separate assembly AST scan.
- Checked constant facts cover literal sizes, named constants and constant
  arithmetic, keeping bounded scalar allocations that are never written as values and
  large byte allocations in the arena. Recursive reference-element size proofs are not
  covered.
- Memory codecs share helpers by encoding, retaining enum bounds and recursive
  type distinctions where needed, rather than duplicating compatible nominal
  types. There is one word geometry and one word codec.
- Checked allocation, word/range access and large zeroing use shared helpers;
  compatible scalar arrays use bulk copies and small scalar helpers permit
  selective inlining. Bounds checks and reference-slot clearing are omitted
  where the surrounding operation already provides the guarantee.

## Further size work

- Caching page coordinates for the lifetime of a local would need invalidation
  on rebinding and handling for objects spanning pages; it is not part of the
  pointer representation.
- Proving bounded encodings for more recursive/reference-element allocations
  needs a representation-aware size analysis; scalar-width rules do not apply.
