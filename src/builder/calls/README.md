# `builder/calls/`: Calls that leave the program

- `ApplicationCall`: an external call as an inner application call.
- `NativePayment`: payments. `Precompile`: the EVM precompiles.
- `DelegateCall`, `ReentryOverlay.cpp`: `delegatecall` as a transient copy of the target's program; the state a
  re-entered call sees (declared in `avm/`).
- `CallResolver`: what a call expression resolves to. `FunctionPointerBuilder`: function-typed values and
  calls through them.
- `AsaIntrinsics`, `Arc4Stdlib`: the library calls of `libs/AVM.sol`: asset and transaction operations, the
  ARC-4 helpers.
- `CallOperands.h`: the operands of a call in solc's evaluation order; `ast/CallOperands.cpp` implements it.

Includes only the folders listed before it in the table of `src/README.md`; `ctest` checks it
(`tests/cmake/IncludeDirectionTest.cmake`).
