# `builder/types/`: Solidity types as AWST types

`TypeMapper` maps a Solidity type to the AWST type that holds its values and owns the per-program services the
lowering reaches through it (the target profile, the program analysis, the artifacts).

- `TypeCoercion`, `IntCoercion`, `ConversionPlan`: conversions between value representations; integer widths,
  signedness and the checks solc makes on a conversion.
- `SolIntType`: the width and sign of a Solidity integer type.
- `EncodedSize`: sizes of encoded values and the error raised when one cannot fit the AVM.
- `FunctionPointerKind`: which representation a function-typed value has.
- `Arc4Defaults`, `Arc4ArrayWidening`: ARC-4 default values and element widening.
- `ReturnWirePlan`, `CallBoundaryPlan.h`: how the results and the parameters of one function are carried in
  each profile. `TypeMapper` keeps them per function. The second is data alone: `abi/CallBoundary.cpp` computes
  it (`TypeMapper::callBoundaryPlan`), and what encodes and decodes by it is declared in `abi/CallBoundary.h`.
- `TargetProfile`: the options as asked for (ABI, events, storage hash, memory, delegation and program-layout
  options), the same for every program. What they make of one program (its role, whether it is delegatable, ...)
  is its plan (`ProgramPlan`, decided by `analysis/CompilationSession`).
  `ScratchLayout`: which scratch slot holds what. `CalldataLocals`: where the call data of the running call is.
- `ApplicationTarget.h`: application ids as addresses, which a conversion to a contract type checks;
  `avm/ApplicationTarget.cpp` implements it.

Includes only the folders listed before it in the table of `src/README.md`; `ctest` checks it
(`tests/cmake/IncludeDirectionTest.cmake`).
