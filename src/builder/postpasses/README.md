# `builder/postpasses/`: Passes over a finished program

They take the AWST roots of a finished program and change them in place; they read no solc AST.

- `StorageWordCache`: within one statement list, reads a storage word once, forwards a written word to later reads,
  and drops a write overwritten before any read.
- `StorageAccessSpecializer`: replaces the generic slot access by the access of a slot known at compile time.
- `SingleDefinitions`: the definitions both passes look up.

Includes only the folders listed before it in the table of `src/README.md`; `ctest` checks it
(`tests/cmake/IncludeDirectionTest.cmake`).
