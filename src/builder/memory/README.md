# `builder/memory/`: The memory model

A memory object is one AVM value or a pointer into the modelled memory (`analysis/` decides which). This folder
is everything that reads, writes, creates or copies an object held by reference, by its offset.

- `EvmMemoryAccess`: the arena in scratch slots: allocation, word and range reads and writes.
- `MemoryLayout`: the layout of an object: word width, head size, the offset of a member or element.
- `EvmMemoryCodec`, `EvmAbiMemoryEncode`: a value copied into memory and read back; ABI encoding straight from
  memory operands.
- `MemoryReference`: an object by its offset: a copy from storage or from another memory object into a fresh
  object, the value read at an offset. Resolving an expression to its reference is `ast/MemoryOperand`.
- `StorageMemoryCopy`: copies between storage and memory. `EvmSlotCopy.cpp`: the copies into storage of
  `storage/slot/EvmSlotLowering`, from storage and from memory, member by member. `CopyEmit.h`: the statement
  builders both share.
- `CalldataReference.h`: a calldata operand as offset and length; `ast/CalldataReference.cpp` implements it,
  since resolving an expression to its operand lowers constructs.

Includes only the folders listed before it in the table of `src/README.md`; `ctest` checks it
(`tests/cmake/IncludeDirectionTest.cmake`).
