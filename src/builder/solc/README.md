# `builder/solc/`: Facts read from solc

What the builder takes from solc's analysis instead of deriving it again. Everything here reads solc's AST,
types and annotations and builds no AWST nodes (`SolcTypes` also casts AWST types, and `SourceAnalysis.h` declares
the per-program plans that `analysis/` computes).

- `SolcFacts`: facts about one node: the arguments of a call in source order, the sources of a reference, the
  kind of a callee, the base functions of an override.
- `SolcFacts_Yul`: the analyses of one inline-assembly block: reachable functions, constants, whether the block
  observes the memory layout, which storage slots it touches. `PreparedAssembly` is the block they run on.
- `CallPlan`: what a call expression calls. `SolcConstFold`: solc's compile-time values.
- `StateVarWalker`: the state variables and the functions of a contract and its bases, most derived first.
- `SourceAnalysis.h`: what every folder reads. `SourceAnalysis`: the facts about the compiled sources (per function,
  what it calls, what its assembly does, how it uses memory). `ProgramPlan`: what is decided from them for one
  emitted program (what it reaches, how it runs, how it holds memory). `analysis/` computes both.
- `FunctionNames`, `SourceLocConvert`, `SolcTypes`, `SolcFwd`: names of emitted subroutines, source locations,
  type queries, forward declarations.

Includes only the folders listed before it in the table of `src/README.md`; `ctest` checks it
(`tests/cmake/IncludeDirectionTest.cmake`).
