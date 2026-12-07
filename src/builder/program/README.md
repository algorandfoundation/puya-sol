# `builder/program/`: One AWST contract per Solidity contract

- `AWSTBuilder`: builds each program `analysis/ProgramSelection` selects (and `<C>__runtime` when one is needed),
  then runs the passes over it.
- `ContractBuilder` and its parts: the approval program: the create split (`_ApprovalProgram`), the deferred
  constructor (`_PostInit`), each function (`_Function`), the modifier chain (`_ModifierChain`), public getters
  (`_PublicGetters`), the EVM-profile router (`_EvmEntryRouter`): selector dispatch, decoding of the arguments,
  `receive` and `fallback`.
- `SubroutineRegistry.hpp`: checks over every emitted root (unique names, references that resolve), the subroutines
  the programs reach, and removal of root subroutines nothing calls.

Includes only the folders listed before it in the table of `src/README.md`; `ctest` checks it
(`tests/cmake/IncludeDirectionTest.cmake`).
