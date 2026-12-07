# `builder/abi/`: Values crossing a boundary

Encoding and decoding of values that enter or leave a program, in both ABI profiles.

- `EvmAbiEncode`, `EvmAbiDecode`, `EvmValueCodec`, `ByteSlice`: the EVM ABI: head and tail layout, one value as
  a 32-byte word, padded reads.
- `AbiValidation`: ARC-4: validation of decoded input.
- `CallBoundary`: how the parameters of one function are carried in each profile (it computes the plan that
  `types/CallBoundaryPlan.h` describes and `TypeMapper` keeps), the encoding and decoding of an argument, and
  the decoding of a call's result.
- `SelectorSemantics`: selectors and signatures; the bytes of a `Panic(uint256)` payload.

Includes only the folders listed before it in the table of `src/README.md`; `ctest` checks it
(`tests/cmake/IncludeDirectionTest.cmake`).
