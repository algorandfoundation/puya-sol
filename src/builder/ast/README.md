# `builder/ast/`: One class per Solidity construct

Each class lowers one solc AST node to AWST.

- `exprs/`, `stmts/`, `calls/`, `members/`: the constructs: operators, assignments, index access, tuples;
  blocks, control flow, `emit`, declarations, inline assembly; calls, `new`, conversions, ABI coding,
  `address.call`, `staticcall`, `transfer` and `send` (`InnerCallHandlers`); member access.
  `calls/GhostCreatorHelper.*.teal`: the source of the helper program `SolNewExpression` embeds as bytes
  (`tests/solidity-semantic-tests/framework/test_embedded_programs.py` checks that they agree).
- `values/`: the operations per Solidity type: integers, addresses, `bytesN`, array indexing, compound
  assignment.
- `ContractContext_Dispatch.cpp`, `CallOperands.cpp`, `CalldataReference.cpp`: the definitions that reach the
  constructs, of classes declared in `context/`, `calls/` and `memory/`.
- `SolExpression`, `SolStatement`, `SolExpressionDispatch`, `SolExpressionFactory`: the base classes and the
  dispatch from a node to its class.
- `MemoryOperand`: an expression of a memory reference type as an operand: the pointer of an existing object,
  a new object created in the arena, or a copy (`memory/MemoryReference` makes the copies).
- `ResolvedLValue`: a place that can be read and written. `RevertBlob`: the payload of `require` and `revert`.
- `ResolvedOperand`: a source operand lowered once: the consumer asks for the same object, an address or the
  value.

Includes only the folders listed before it in the table of `src/README.md`; `ctest` checks it
(`tests/cmake/IncludeDirectionTest.cmake`).
