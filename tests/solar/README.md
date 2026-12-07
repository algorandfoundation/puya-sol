# Solar-derived tests

Material taken from [Solar](https://github.com/paradigmxyz/solar), Paradigm's Solidity compiler in Rust
(MIT/Apache-2.0), and from the projects around it. Solar is not used as a frontend here: solc stays the
frontend, and everything below runs through puya-sol as usual.

## Solar

- A Rust Solidity compiler: Solidity → AST → HIR → MIR (typed; still knows mappings and checked arithmetic)
  → EVM IR → bytecode. It is the parser behind `forge lint` and `forge fmt`, and generates EVM code since
  v0.3 (`forge build --use solar`). Not for production yet, by its own README.
- Claims (README, [blog post](https://www.paradigm.xyz/writing/solar-100-faster-solidity), solc 0.8.38):
  about 100× faster builds than solc via-IR, 5% less runtime gas, 26% cheaper deploys, 29% smaller code over 15
  real contracts.
- Correctness: real contracts deployed to a local node and replayed against both compilers' builds.
- Worth reading:
  - `docs/SOLC_DIVERGENCE.md`: every place Solar deliberately differs from solc, so a list of subtle solc
    behaviours we must match.
  - `docs/MIR.md`: the typed IR design.
  - `docs/TAGS.md`: the `@custom:solar-*` NatSpec tags. puya-sol ignores them (behaviour changes only through
    named options).

## Contents

| Folder | What | Status |
|---|---|---|
| `safe-solady/` | Upstream Solady vs Paradigm's assembly-free port, AVM sizes per library, contract and function | sizes done; runtime cost not yet |
| `solc-divergence/` | Probes for the `SOLC_DIVERGENCE.md` entries with run-time behaviour, vs solc on py-evm | 20 tests, all pass |
| `run-call/` | Solar's `//@ run-call: fn args => result` runtime tests, filtered to what solc accepts | planned |
| `projects/` | Compile sweep over Solar's 16 standard-JSON project inputs (`testdata/projects`) | planned |
| `foundry/` | Solar's 40 small Foundry projects (`tests/foundry`) | maybe later |

## safe-solady

Paradigm rewrote Solady in plain Solidity ("Assembly and unchecked remain only in small functions tagged for
review"):

- **Source:** [paradigmxyz/solady](https://github.com/paradigmxyz/solady), branch `feat/safe-solady-no-assembly`,
  pinned at commit `45e8ec9` (2026-10-29).
- **Base:** Solady 0.1.26. The port audits itself against an archive of that release
  (`benchmarks/checked/upstream-solady-0.1.26.json.gz`), and that archive is our upstream leg too.
- **What is measured:** 39 of the port's 114 source files have no inline assembly (upstream Solady has 1,579
  assembly blocks; the port 615). The 29 we measure are those 39 minus `Milady.sol` (an import index),
  `ERC1967FactoryConstants` (constants only) and the `src/utils/g/` copies (same libraries, file-level structs):
  - 17 libraries: Base58, Base64, DateTimeLib, ECDSA, EnumerableMapLib, EnumerableSetLib, FixedPointMathLib,
    JSONParserLib, LibBit, LibBitmap, LibMap, LibPRNG, LibRLP, MerkleTreeLib, SafeCastLib, SemVerLib,
    SignatureCheckerLib.
  - 12 contracts: ERC20, ERC20Votes, ERC2981, ERC4626, ERC6909, WETH, EIP712, Initializable,
    EnumerableRoles, TimedRoles, CallContextChecker, UpgradeableBeacon.
- **Not fully assembly-free:** some measured sources import files that still have assembly in the port: LibBytes
  (Base64, LibBit), SafeTransferLib (ERC4626), LibString, UUPSUpgradeable, and the mocks the contracts are measured
  through: Brutalizer (75 blocks) and MockERC6909 (2), the same in both legs. `manifest.json` records assembly
  blocks per vendored file.

Files:

- **`upstream/`, `safe/`:** the vendored import closures of both legs (Solady's MIT licence in `LICENSE.txt`). The
  mocks under `test/` are upstream's in both legs.
- **`harness/`:** one file per library, identical for both legs:
  - `<Lib>All` wraps every API.
  - `<Lib>__<fn>` wraps one API, giving per-function sizes.
  - Each wrapper is an external function forwarding to the library call; storage parameters are harness state.
  - The port's own benchmark uses the same method.
  - Contracts are measured through Solady's mocks (`test/utils/mocks/`), or directly when they are concrete.
- **`manifest.json`:** pins, file hashes, and every API, wrapped or skipped (with the reason).
- **`sizes.txt`:** the committed table: approval bytes and static TEAL instructions per leg, and the safe/upstream
  ratio `x`. These are program sizes, not runtime cost.

Everything compiles with `--contract-abi evm`. Solady is EVM code: it casts `uint160(address)` and packs
addresses into slots, which the default ARC-4 profile, with its 32-byte accounts, refuses.

Results (2026-11-28), from `sizes.txt`:

- **472 functions measured** (`<Lib>__<fn>`): the port is smaller for 372, equal for 35, larger for 65.
  Geometric mean 0.91×.
- **Where the port wins:** smallest per-function ratios were MerkleTreeLib.root 0.48×, ECDSA.tryRecover 0.50×,
  MerkleTreeLib.leaf 0.51×, ECDSA.recover 0.57×; EnumerableMapLib.contains 0.73–0.79×, SafeCastLib all 0.80–0.88×.
- **Where it loses:** byte-string encoders, where assembly word tricks became byte loops. Base64 2.0–2.6×,
  Base58 2.1–2.4×, JSONParserLib.parseUint 1.78×, one of the two `toEthSignedMessageHash` 1.70× (the other 0.88×),
  LibRLP.computeAddress 2.71×.
- **Contracts (mocks):** port ERC20 0.78×, ERC20Votes 0.63×, ERC4626 0.84×, ERC6909 0.85×, EIP712 0.68×,
  Initializable 0.92×, EnumerableRoles 1.05×, TimedRoles 0.95×.
- **Only the port compiles:**
  - WETH and UpgradeableBeacon: upstream reads `codesize` in assembly, which the AVM lacks.
  - CallContextChecker fails on both legs: upstream uses `extcodecopy`; the port imports UUPSUpgradeable, which
    still reads `codesize`.
- **Partly measured:** JSONParserLib and LibRLP have only 4 and 5 functions. The port's `Item`/`List` handles
  are recursive structs, which no external wrapper can take or return; measuring the rest needs hand-written
  wrappers (for example parse and query in one call).
- **Caveat:** these are program sizes. Runtime cost (opcode budget per call) is not measured yet, and byte
  loops cost more at run time than in bytes.

```bash
# regenerate vendored sources + harnesses (needs a clone of the port at 45e8ec9, and solc 0.8.37 for the AST)
python3 tests/solar/safe-solady/generate.py --port <clone>
# compile everything on both legs (same flags and backend cache as tests/sizes/sizes.py)
python3 tests/solar/safe-solady/compare.py --write
python3 tests/solar/safe-solady/compare.py --only Base64 WETH   # prints those rows; not with --write or --check
# part of the full validation: fails when sizes.txt is not what today's compiler gives
python3 tests/solar/safe-solady/compare.py --check
```

## solc-divergence

Solar's `docs/SOLC_DIVERGENCE.md` lists every place Solar deliberately behaves differently from solc. Read the
other way round, it is a list of subtle solc behaviours puya-sol has to reproduce. These probes cover the
entries with run-time behaviour. The rest are frontend-only, or code that solc rejects.

| Probe | Entry | What solc does |
|---|---|---|
| `codegen_013_constants_arithmetic_mode` | CODEGEN-013 | re-evaluates a constant's initializer per use: panics checked, wraps in `unchecked` |
| `codegen_001_assembly_dirty_bits` | CODEGEN-001 | keeps dirty high bits from assembly; cleans at compare, arithmetic, encode, key |
| `codegen_005_dirty_storage_array_index` | CODEGEN-005 | legacy cleans a dirty storage index; via-IR uses the raw word and panics |
| `codegen_004_getter_out_of_bounds` | CODEGEN-004 | generated getters revert empty out of bounds; indexing panics 0x32 |
| `codegen_011_abicoder_v1` (+ `_v2_reference`) | CODEGEN-011 | legacy v1 cleans dirty arguments; via-IR and v2 revert |
| `codegen_012_function_pointer_suffixes` | CODEGEN-012 | `f.address` / `f.selector` keep raw words in assembly |
| `codegen_010_free_memory_pointer` | CODEGEN-009/010 | trusts whatever assembly stores at 0x40; constant-address memory survives calls |
| `typeck_006_oversized_copy` (+ `_struct_copy`) | TYPECK-006 | compiles copies of `uint256[2**64]` storage arrays and of structs holding one; they panic 0x41 |

How the pieces fit:

- `cases.py` lists each probe's calls, in order, on one deployment. Raw calldata is allowed, for dirty words
  that no encoder produces.
- `evm_oracle.py` runs them on py-evm with solc 0.8.39, legacy and via-IR, optimizer off and on. None of the
  results depends on the optimizer. It writes `expected.json`.
- `test_solc_divergence.py` runs the same calls on puya-sol, under the EVM ABI, in the matching pipeline, and
  compares the raw return and revert data.
- Two known differences are accepted, and nothing else:
  - Panic codes other than 0x01 and 0x51 are empty reverts (`evm/wire-conventions.md`, "Panic codes").
  - The calls in `cases.DOCUMENTED`, each with the docs page that documents it.

```bash
tests/chainwide-historical-diff/.evmvenv/bin/python tests/solar/solc-divergence/evm_oracle.py --write
cd tests/solidity-semantic-tests && pytest ../solar/solc-divergence -n 2    # LocalNet or PUYASOL_ALGOD_PORT
```

Findings (2026-11-03), and what became of them:

1. **Fixed: `f.address := v` was silently cut to 64 bits** (CODEGEN-012). Yul suffix assignment now goes through
   the same application-namespace check as an ABI-decoded pointer. A word that names no application reverts; zero
   and application addresses are stored. The address is the whole word in the ARC4 profile (bits above 160 revert,
   an accepted divergence: `evm/address-words-arc4.md`) and its low 160 bits in the EVM profile. Regression:
   `puyasolRegression/test_yul_function_pointer_address.py` (both profiles). Documented in
   `evm/buffers-precompiles-calls.md`. solc's `comparison_operator_for_external_function_cleans_dirty_bits` is
   a strict xfail in the ARC4 profile for that reason.
2. **Fixed: dirty bits through an internal call's return** (CODEGEN-001). solc carries `0x1ff` through
   `id(x)`, and so does puya-sol: a narrow word assembly wrote crosses internal call arguments and results, modifier
   and base constructor arguments and conversions to its own type as it is. Regression:
   `puyasolRegression/test_yul_word_boundaries.py`. Still documented in `evm/other-entries.md`: `.selector` assigned
   in assembly keeps 4 bytes, and the other differences listed there.
3. **Documented: dirty storage-array index under via-IR** (CODEGEN-005). puya-sol cleans the index in both
   pipelines (legacy's behaviour); solc's via-IR panics. See `evm/other-entries.md`.
4. **Fixed: fixed storage-array copies over 256 slots did not compile.** As fixed on 2026-11-03: up to 256 slots
   the copy was unrolled exactly as before (all four size tables zero-diff); above 256, it copied in counted loops; above
   2^64 − 1 elements it reverts, as solc panics 0x41. Regression:
   `puyasolRegression/test_fixed_storage_copy_large.py`. Measured, with `--contract-abi evm`, approval bytes and
   simulate opcodes per call, measured 2026-11-03:

   | copy | bytes | opcodes | per slot |
   |---|---|---|---|
   | `uint256[256]` (unrolled) | 4,156 | 8,483 | 33 |
   | `uint256[257]` (loop) | 208 | 17,521 | 68 |
   | `uint256[1000]` (loop) | 208 | 68,045 | 68 |
   | `uint8[8192]` / `uint8[8193]` | 4,156 / 304 | 8,483 / 16,715 | |
   | `uint24[2560]` / `uint24[2561]` | 4,925 / 305 | 8,739 / 16,971 | |

   The loop recomputed each slot's page box name and offset, and checked the box exists. The same day copies from
   48 slots moved a page run at a time: `uint256[256]` 821 opcodes, `uint256[257]` 1,511, `uint256[1000]` 5,639,
   each a 905 B program. Copies now follow the storage format's rule: a value that fits 4 KiB is read and written
   whole; a larger one moves a storage page run at a time (`internals/storage-format.md`, "Copying and addressing
   limits").
5. **Fixed: a struct holding a large fixed array could not be copied.** The copy read the whole struct as one AVM
   value: from `uint256[300]` "fixed-array value exceeds AVM value capacity", and for `uint256[2**64]` "Solidity
   array length exceeds the compiler's addressable range"; the first was followed by a segfault. Copies of values that may
   exceed 4 KB now go member by member and element by element as solc's do, a storage page at a time, between
   storage locations and between storage and memory (`internals/storage-format.md`, "Copying and
   addressing limits"). A struct over 2**64 - 1 elements reverts, where solc panics 0x41. Regression:
   `puyasolRegression/test_large_aggregate_copy.py`.
