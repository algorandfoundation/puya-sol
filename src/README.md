# `src/`: the puya-sol frontend

solc parses and type-checks the sources; `builder/` lowers solc's typed AST to AWST; `awst/` holds that tree and
writes it as `awst.json`; `driver/` runs the whole and hands the file to Puya, which emits the TEAL programs and the
ARC-56 app spec.

```mermaid
flowchart LR
    sol[".sol"] --> solc["solc<br/>parse, type-check, analyze"]
    solc -->|typed AST| builder["builder/"]
    builder --> awst["awst.json"]
    awst --> puya["Puya"]
    puya --> teal["TEAL"]
    puya --> arc56["ARC-56"]
```

One folder is one subsystem, and each top-level folder is one namespace: `puyasol::driver`, `puyasol::awst`,
`puyasol::builder`.

## Top level

| Path | Role in compilation |
|---|---|
| `driver/` | `main.cpp`: parse options, load the sources into solc, run `parseAndAnalyze`, call the builder, write artifacts, invoke Puya. Command-line options (`CliOptions`), solc setup (`CompilerSetup`: EVM version, import paths, remappings), Puya's options file (`OptionsWriter`), the Puya run (`PuyaRunner`), the strict hex decoder of address and template options (`HexBytes`), output files and the artifact manifest (`ArtifactIO`), and artifact publication around the Puya run (`ArtifactPublisher`: target validation, stale-output cleanup, the records of box-provisioned children's programs, the phased `artifact-manifest.json`; `--finish-backend` runs the part after the backend alone, for a tool that ran Puya itself). |
| `awst/` | The AWST data model, Puya's input language: node types (`Node.h`), types (`WType`), traversal (`Visit.cpp`), the type agreement Puya does not check itself (`TypeCheck.cpp`), and `AWSTSerializer`, which turns the tree into the JSON Puya reads. Everything the builder produces is made of these nodes. |
| `builder/` | Solidity to AWST (below). |
| `libs/` | `AVM.sol`, the bundled Solidity library for Algorand-native operations (assets, transaction fields, ARC-4 helpers). |
| `Logger.*`, `SourceLocation.h` | Diagnostics and the source location a diagnostic and an AWST node carry. |
| `AvmLimits.h` | The Algorand protocol's limits under go-algorand's names (largest byte value, program sizes, minimum balances), each with the consensus versions it holds for: `builder/` and `driver/` read them. |

## `builder/`: Solidity to AWST

Listed from the lowest folder to the highest. A file includes its own folder and the lower folders (those listed
before it in this table), never a higher one; `ctest` checks it (`tests/cmake/IncludeDirectionTest.cmake`).

A header is in the lowest folder that uses its declarations. A definition that needs a higher folder is in a `.cpp`
of that folder: `X.cpp` when all of X's definitions are there, usually `X_<Part>.cpp` when some are. The table names
each.

| Folder | Role |
|---|---|
| `solc/` | Facts read from solc instead of re-derived: call plans, solc's compile-time values, and `SolcFacts_Yul`, the analyses of each inline-assembly block (reachable functions, constants, memory-layout observation, storage-slot access). `SourceAnalysis.h` declares the facts about the compiled sources and the plan of one emitted program, which every folder reads; `analysis/` computes them. |
| `types/` | `TypeMapper`: Solidity types to AWST types; integer and value conversions (`TypeCoercion`, `IntCoercion`, `ConversionPlan`); ARC-4 defaults and array widening; encoded sizes; how the return values of a function are carried (`ReturnWirePlan`). What the mapping runs under: `TargetProfile` (the flags), the scratch-slot layout, the calldata locals. `CallBoundaryPlan.h` (the parameters of a call, as data; `abi/` computes it) and `ApplicationTarget.h` (application ids as addresses; `avm/` implements it). |
| `context/` | The state a lowering runs in: `ContractContext` (the services of the program, the effect frames, the entry points for lowering an expression) and `TranslationContext` (the scopes of the function being lowered). The entry points that reach the constructs are defined in `ast/ContractContext_Dispatch.cpp`, and those that give the Yul word of a value solc moves without cleaning in `ast/AssemblyWord.cpp`. |
| `avm/` | The AVM target: `ExecutionContext` (`this`, `msg.sender`, `msg.value`, the delegate prologue), `ApplicationTarget.cpp`, `EvmFeaturePolicy` (which EVM features are allowed, and under which `--allow-divergence` name), cross-chain accounts, what a program accumulates while it is built (`BuildArtifacts`), big-integer math (`BigUIntMathHelpers`), `code.length`, RIPEMD-160. `ReentryOverlay.h` (the state a re-entered call sees; `calls/` implements it). |
| `abi/` | Values crossing a boundary: EVM ABI encode and decode, ARC-4 validation, selectors, and `CallBoundary` (the plan of a call's parameters, its arguments and its result). |
| `storage/` | Persistent storage: solc's slot layout (`StorageLayout`), the global-state keys of immutables (`StorageMapper`), and `slot/`: the page box a slot names, reading and writing slot words and whole values, the slot word codec, and the storage subroutines a program carries (`slot/runtime/`). Transient storage too. |
| `memory/` | The memory model: the scratch-slot arena (`EvmMemoryAccess`), the layout of an object (`MemoryLayout`), values in memory (`EvmMemoryCodec`, `EvmAbiMemoryEncode`), copies and reads of an object by its offset (`MemoryReference`), copies between storage and memory (`StorageMemoryCopy`), and `EvmSlotCopy.cpp`, the copies into storage of `storage/slot/EvmSlotLowering`, from storage and from memory. `CalldataReference.h` (a calldata operand; `ast/` implements it). |
| `calls/` | Calls that leave the program: external calls as inner transactions, native payments, precompiles, delegate copies, re-entry overlays; call-target resolution and function pointers; the library calls of `libs/AVM.sol` (`AsaIntrinsics`, `Arc4Stdlib`). `CallOperands.h` (the operands of a call in solc's evaluation order; `ast/` implements it). |
| `router/` | The entry of a call: the ARC-4 router (`SelectorRouter`), the conditions a route checks, the lifecycle routes, the constructor's wire plan, the default (receive and fallback) routes. |
| `analysis/` | Per-program decisions made before lowering. `ProgramSelection` chooses which contracts and libraries become programs; `CompilationSession` chooses each program's plan, its role included; `SourceAnalysis.cpp` gathers the facts about every function (calls, assembly, memory use) and what one program reaches; `MemoryRepresentation.cpp` decides which memory objects become stack values; `AssemblyWords.cpp` decides which narrow value declarations hold the whole Yul word. |
| `yul/` | Inline assembly: `AssemblyBuilder` and one file per family of builtins (arithmetic, memory, storage, calldata, control flow, calls). Every Yul function becomes a subroutine. |
| `ast/` | One class per Solidity construct (`exprs/`, `stmts/`, `calls/`, `members/`): binary operations, assignments, index access, `emit`, control flow, `new`, member access, `address.call`. Each lowers its solc AST node to AWST. `values/` holds the operations per Solidity type (integers, addresses, `bytesN`): checked arithmetic, conversions, comparisons, array indexing. `MemoryOperand` resolves an expression of a memory reference type to its reference. |
| `postpasses/` | Passes over a finished program: storage-read sharing and caching (`StorageWordCache`), compile-time slot specialization (`StorageAccessSpecializer`). |
| `program/` | One AWST contract per Solidity contract. `AWSTBuilder` builds each selected program (and its runtime-only program `<C>__runtime` when one is needed) and runs the passes over it; `ContractBuilder*` builds the approval program: the create split, the deferred constructor (`__postInit`), each function, the modifier chain, public getters, super calls, the EVM-profile router. |

The design behind these is described in the docs: architecture, memory model, storage format and calls
(`docs/src/content/docs/internals/`).
