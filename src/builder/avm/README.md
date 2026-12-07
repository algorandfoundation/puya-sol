# `builder/avm/`: The AVM target

What the emitted program runs on, and the operations that have no Solidity construct of their own.

- `ExecutionContext`: `this`, `msg.sender`, `msg.value`, the call tag, the prologue of a delegate copy.
- `ApplicationTarget.cpp`: application ids as addresses (declared in `types/`). `XchainAccounts`: accounts of
  other chains.
- `EvmFeaturePolicy`: which EVM features are accepted, and under which `--allow-divergence` name.
- `BuildArtifacts`: what a program accumulates while it is built: shared helper subroutines, queued bodies,
  the scratch slots and helper shapes its code needs.
- `BigUIntMathHelpers`, `BuilderOps`: arithmetic on 256-bit values: wrapping, shifts, exponentiation, signed
  division; the operators a builder names.
- `AppCodeSizeLowering` (`code.length`), `Ripemd160Builder`.
- `ReentryOverlay.h`: the state a re-entered call sees; `calls/ReentryOverlay.cpp` implements it.

Includes only the folders listed before it in the table of `src/README.md`; `ctest` checks it
(`tests/cmake/IncludeDirectionTest.cmake`).
