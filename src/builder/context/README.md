# `builder/context/`: The state a lowering runs in

- `ContractContext`: the services of the program being built (the type mapper, storage), the effect frames an
  expression's statements are collected in, and the entry points for lowering an expression. The entry points
  that reach the construct classes (`buildValue`, `evaluateForEffects`) are defined in
  `ast/ContractContext_Dispatch.cpp`.
- `TranslationContext`: the scopes of the function being lowered: its bindings, its return plan, the loop and
  block it is in.
- `MemoryAddress`: the address of an object in memory, a type of its own: a uint64 value is not one.

Includes only the folders listed before it in the table of `src/README.md`; `ctest` checks it
(`tests/cmake/IncludeDirectionTest.cmake`).
