# `builder/analysis/`: Decisions made before lowering

Facts about the compiled sources, computed once from solc's AST, and what is decided from them for each emitted
program before any of its functions is lowered. Both are declared in `solc/SourceAnalysis.h`, which every folder
reads; this folder computes them.

- `ProgramSelection`: which contracts of the compiled sources become programs: those of the given files, and from
  imported files what a selected program creates, links or names as a library value.
- `CompilationSession`: the state of one compiler invocation. It keeps the options and the source facts, and for the
  program being built its plan (its role included), its artifacts, its type mapper and its function-pointer
  registry, each replaced as a whole when the next program begins.
- `SourceAnalysis.cpp`: per function: what it calls, what its assembly does, how it uses memory, which parameters
  it writes (`SourceAnalysis`); per program: what it reaches, what calls what in it (the calldata frame and the
  halt and memory analyses follow these calls alone) and what its call sites bind (`ProgramPlan`).
- `MemoryRepresentation.cpp`: which memory objects are held as one AVM value and which by reference, and
  `mayExceedOneValue`, the one test for an object without a size bound.
- `AssemblyWords.cpp`: which narrow values keep the whole Yul word inline assembly wrote, as solc moves it without
  cleaning it (copies, conversions to the same type, internal call and user-defined operator arguments and results,
  modifier and base constructor arguments), and which parameters and results pass that word.

Includes only the folders listed before it in the table of `src/README.md`; `ctest` checks it
(`tests/cmake/IncludeDirectionTest.cmake`).
