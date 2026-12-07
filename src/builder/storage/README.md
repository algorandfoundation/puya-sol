# `builder/storage/`: Persistent and transient storage

Storage follows solc's slot layout; every word keeps its EVM slot number and lives in a page box.

- `StorageLayout`: solc's layout of a contract's state variables. `StorageMapper`: the global-state keys of
  immutables.
- `StoragePlace`: a place in storage.
- `TransientStorage`: `transient` variables and `tload`/`tstore`.
- `slot/`: reading and writing slot words and whole values (`EvmSlotLowering`, `EvmSlotValueLowering`), a slot
  handle and its box operations (`SlotHandleAccess`), the codec of one word (`SlotWordCodec`). The copies into
  storage of `EvmSlotLowering` read memory too and are in `memory/EvmSlotCopy.cpp`.
- `slot/runtime/`: the subroutines a program carries for dynamic access: words, `bytes`, dynamic arrays.
  `StorageRoutines.h` declares each once (its name, what a call of it does to storage); ids are made from that
  table and the passes of `postpasses/` compare ids with it.

Includes only the folders listed before it in the table of `src/README.md`; `ctest` checks it
(`tests/cmake/IncludeDirectionTest.cmake`).
