# `builder/yul/`: Inline assembly

`AssemblyBuilder` lowers one inline-assembly block; every Yul function becomes a subroutine. One file per
family of builtins: arithmetic, signed operations, shifts, memory, storage, calldata, data, control flow, calls
to precompiles, user functions. `AssemblyBoundary` is the hand-over of Solidity locals to a block and back.

Includes only the folders listed before it in the table of `src/README.md`; `ctest` checks it
(`tests/cmake/IncludeDirectionTest.cmake`).
