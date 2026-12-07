---
title: "Compiler options in depth"
description: "What each puya-sol command-line option changes in the compiled program and its outputs, when to use it, and how options combine."
---

This page explains every option of `puya-sol --help` in the groups of the [CLI reference](cli.md). Examples write
the compiler as `build/puya-sol` and Puya as `puya/.venv/bin/puya`.

Usage errors (a malformed value, a missing value, an unknown choice) print `Error: ...` and exit with status 2; an
unknown option prints `Unknown option: <arg>. Run <program> --help for the options.` and exits with status 2 too.
Option conflicts are reported before any source is read, the first one found stops the run, and the exit status is 2.
Errors found while compiling the source exit with status 1, and a backend that fails exits with status 3
([exit status](cli.md#exit-status)).

## Input and output

### `--source <file>`

**What it does**: names a Solidity source file. The first `--source` is the main file: diagnostics and source
locations are reported against it. Several spellings of the same file count once; two different files that map to
the same solc source unit name are an error ("Source unit name collision detected: ...").

**Which contracts are built**: every contract a `--source` file declares that is neither an interface nor abstract
becomes a program, and so does every library it declares that has a public or external function, when each of
those functions can be called through the ABI. A function that takes or returns a storage reference can be called
only in a delegate copy that runs on its caller's storage: a library with one is built under `--delegatable` only,
and without it the compile warns and names the function. From the files those import, a contract or library
becomes a program only when a built program needs it to run:

- a contract it creates with `new`;
- a library named by `--link-library` whose public function it calls;
- a library whose address it takes (`address(L)`, the library's application), in a program built with
  `--delegatable` or `--delegate-calls`; in any other program the expression is an error.

Anything else in an imported file is not built, so code the AVM cannot run in an unused contract does not fail the
compile. The log names what was left out (`not built, declared in an imported file and needed by no program: ...`).
To build a contract of an imported file, give that file with `--source` as well. A compile whose `--source` files
declare no contract is an error. A file that holds several contracts (a flattened project) has all of them built.
For comparison, solc's command line emits every contract of every file it loads, and its JSON interface names the
wanted files and contracts (`outputSelection`).

**When to use it**: always; repeat it for every file whose contracts you want built.

**Example**:

```bash
build/puya-sol --source src/Token.sol --source src/Vault.sol --import-path src \
  --puya-path puya/.venv/bin/puya
```

**Interactions and constraints**: required; without it the compiler prints
`error: --source is required. Run <program> --help for the options.` and exits with status 2. An unreadable file is
`Cannot read source file: <path>`. The source text reaches solc unchanged, so an
incompatible `pragma solidity` is a compile error, as in solc.

### `--import-path <path>`

**What it does**: adds an import root. Each path becomes a solc include path and an allowed directory. The import
path with the fewest path components that contains the main file becomes solc's base path; without one, the base
path is the parent of the main file's directory. A `node_modules` directory under the base path is added as an include
path automatically (for `@openzeppelin/...` imports), and so is the bundled library root that holds `libs/`
(`import {ARC4} from "libs/AVM.sol";`; see [the AVM library](avm-library.md)).

**When to use it**: pass the source root of the project, so that `--source` files and imports resolve to the same
source units. Repeat it for each additional root.

**Example**:

```bash
build/puya-sol --source contracts/Pool.sol --import-path contracts --import-path lib \
  --puya-path puya/.venv/bin/puya
```

**Interactions and constraints**: repeatable. See [compiling contracts](../getting-started/compiling.md#sources-and-imports).

### `--remapping <map>`

**What it does**: adds a solc import remapping, `prefix=target`, parsed by solc's own remapping parser. A remapped name
with a relative target is then looked up like any other import, under the base path and the include paths, so such a
target is a path relative to one of the `--import-path` roots (or empty, when a root is the target directory itself). A
remapped name with an absolute target (`@lib/=/abs/path/lib/`) is looked up under those paths as well, as solc does (a
tree that keeps `/abs/path/lib/X.sol` at `<import path>/abs/path/lib/X.sol` compiles); when none holds it, it names its
file by itself.

**When to use it**: for alternate import spellings, as in solc and Foundry projects (`@oz/=lib/openzeppelin-contracts/`).

**Example**:

```bash
build/puya-sol --source src/A.sol --import-path src --import-path . \
  --remapping @oz/=lib/openzeppelin-contracts/ --puya-path puya/.venv/bin/puya
```

**Interactions and constraints**: repeatable. A value that solc's parser refuses (no `=`, or an empty prefix) is a
usage error: `Error: --remapping expects [context:]prefix=target, got '<map>'`, exit status 2. The directory of an
absolute target is allowed for imports, as solc allows it, but is not an import path: only names remapped to it are
read from it.

### `--output-dir <dir>`

**What it does**: sets the directory for every artifact (default `out`). For each contract the backend writes
`<Contract>.approval.teal`, `<Contract>.clear.teal`, their `.bin` files and `<Contract>.arc56.json`. The frontend
writes `awst.json`, `options.json` (the Puya options it derives from the command line) and `artifact-manifest.json`
(byte length and SHA-256 of each artifact, and the run's phase: `frontend-only`, `frontend-ready` or
`backend-complete`).

**When to use it**: whenever `out` is not the place you want. Give each compilation its own directory, above all
when several run at once: the manifest takes the hashes of `awst.json` and `options.json` when the frontend writes
them and does not check them again after the backend, so two compiles sharing a directory can mix their files.

**Example**:

```bash
build/puya-sol --source src/Token.sol --output-dir build/token --puya-path puya/.venv/bin/puya
```

**Interactions and constraints**: a file name holds at most 255 bytes, so a program's name may have 241 characters (224
with `--output-ir`, whose intermediate files have longer names; a logic signature's name, 250 or 233); a longer one
is a compile error. A program the compiler adds under a derived name, such as `<Contract>__runtime`, is checked
under that name. Under `--contract-abi evm` the manifest lists each contract's lifecycle routes.

### `--puya-path <path>`

**What it does**: names the Puya backend executable. The frontend runs it on `awst.json` and `options.json`, then
checks the artifacts it wrote and records them in the manifest (phase `backend-complete`). Puya runs at the compiler's
log level, except that at the default `info` it runs at `warning`: its progress lines show with `--log-level debug`.
When the backend exits with a non-zero status the compiler exits with status 3 (a backend stopped by signal n gives
128 + n).

**When to use it**: every full compilation. The repository's backend is `puya/.venv/bin/puya`.

**Example**:

```bash
build/puya-sol --source src/Token.sol --puya-path puya/.venv/bin/puya
```

**Interactions and constraints**: required unless `--no-puya`; without either the compiler stops with
`error: --puya-path is required (or use --no-puya)`. The backend runs with the caller's environment except
`PYTHONPATH`, which would put another Puya's modules ahead of the one at this path.

### `--no-puya`

**What it does**: stops after the frontend. The output directory receives `awst.json`, `options.json` and a manifest
with phase `frontend-only`; no TEAL, bytecode or ARC-56.

**When to use it**: to check that a source compiles through the frontend (all Solidity-level diagnostics, including
`--allow-divergence` errors, are frontend diagnostics), or to inspect the AWST.

**Example**:

```bash
build/puya-sol --source src/Token.sol --no-puya --output-dir /tmp/token-awst
```

**Interactions and constraints**: makes `--puya-path`, `--optimization-level` and `--output-ir` irrelevant (the last
two are still written to `options.json`).

### `--dump-awst`

**What it does**: prints the AWST JSON to stdout as well, after `awst.json` has been written. The content is the same
as the file.

**When to use it**: piping the AWST into another tool, or a quick look without opening the output directory.

**Example**:

```bash
build/puya-sol --source src/Token.sol --no-puya --dump-awst | jq '.[].name'
```

**Interactions and constraints**: log messages go to stderr, so stdout carries only the JSON.

### `--output-ir`

**What it does**: sets Puya's `output_ssa_ir`, `output_optimization_ir`, `output_destructured_ir` and
`output_memory_ir` options in `options.json`, so the backend also writes its intermediate representations: one file
per stage in `<Contract>.ir/` next to the TEAL, each listed in `artifact-manifest.json` as `<Contract>.ir/<file>`.

**When to use it**: debugging generated code below the AWST level, or comparing optimizer passes.

**Example**:

```bash
build/puya-sol --source src/Token.sol --output-ir --puya-path puya/.venv/bin/puya
```

**Interactions and constraints**: has no effect with `--no-puya`.

### `--output-evm-abi`

**What it does**: writes `<Contract>.abi.json` beside each application program of the compile, that of a contract or
of a library ([which ones are built](#--source-file)): its JSON ABI, the file `solc --abi --pretty-json` prints. It
lists the contract's functions, with the types of their parameters and results, its constructor, events and custom
errors, and `receive` and `fallback` when it has them. The functions are the ones the program routes: a function that
the compiler cannot route is a compile error in the EVM profile. A logic signature has no such file.
`artifact-manifest.json` records each file with the role `frontend-evm-abi`.

**When to use it**: to call an EVM-profile contract. Its ARC-56 file lists no methods, because an ARC-56 client
derives an ARC-4 selector and ARC-4 arguments, which such a program does not take. An EVM ABI library builds a call
from the JSON ABI instead: the first four bytes of the keccak-256 of `name(types)` go in the first application
argument, the EVM ABI encoding of the arguments in the second, and the results are EVM-encoded in the last log, after
its 4-byte prefix ([calling an EVM-profile contract](../getting-started/calling-and-testing.md#calling-an-evm-profile-contract)).

**Example**:

```bash
build/puya-sol --source src/Pool.sol --contract-abi evm --output-evm-abi --puya-path puya/.venv/bin/puya
```

**Interactions and constraints**: requires `--contract-abi evm`; without it the run stops with
`--output-evm-abi requires --contract-abi evm`. Two kinds of entry describe something the program does differently:

- **Events.** An event is logged in the EVM's form, which the entry describes, only with
  [`--events evm`](#--events-mode). With the default `--events arc28` the log is an ARC-28 record, in which `indexed`
  means nothing.
- **Custom errors.** A revert carries the selector of the error's entry, followed by its arguments ARC-4-encoded,
  not EVM-encoded ([wire conventions](../evm/wire-conventions.md)).

The constructor's entry gives its parameters; the call that runs it is `__postInit`, whose signature and selector are
in `artifact-manifest.json` under `lifecycle` ([deploying](../getting-started/deploying.md)). A compile without the
option removes the file an earlier compile left in the output directory.

### `--no-output-logs`

**What it does**: the compiler no longer writes its log to `puya-sol.log` in the output directory. Messages still go
to the terminal.

**When to use it**: scripted or repeated runs that do not need a log file per output directory.

**Example**:

```bash
build/puya-sol --source src/Token.sol --no-output-logs --puya-path puya/.venv/bin/puya
```

**Interactions and constraints**: none.

### `--log-level <level>`

**What it does**: the minimum severity printed: `debug`, `info` (default), `warning` or `error`. Puya gets the same
level, except `warning` for `info`.

**When to use it**: `warning` or `error` for quiet scripted builds; `debug` when investigating the frontend (for
example, remappings are logged at debug level).

**Example**:

```bash
build/puya-sol --source src/Token.sol --log-level warning --puya-path puya/.venv/bin/puya
```

**Interactions and constraints**: another value is a usage error:
`Error: --log-level expects debug, info, warning, or error; got 'verbose'`.

### `--finish-backend`

**What it does**: runs only the step that follows the backend, on an output directory that already holds a frontend
run's `awst.json`, `options.json` and manifest (phase `frontend-only` or `frontend-ready`) and the files a backend wrote
from them. It checks the two frontend files against the manifest, checks the backend's artifacts as a full run does,
records the programs of `--child-programs-via-box` children and publishes the manifest with phase
`backend-complete`. No source is read and no backend is started; the result is the output directory of a full run.

**When to use it**: for tools that ran the backend themselves, for example a test harness that keeps one `puya serve`
process and sends it the `awst.json` of many compilations. An ordinary compilation does not need it: `--puya-path` runs
the backend and this step.

**Example**:

```bash
build/puya-sol --source src/Token.sol --no-puya --output-dir out
puya/.venv/bin/puya --awst out/awst.json --options out/options.json
build/puya-sol --finish-backend --output-dir out
```

**Interactions and constraints**: takes `--output-dir` and `--log-level`; a `--source` beside it is a usage error
(status 2). The run stops with status 1 and `Cannot read frontend artifacts: ...` when the manifest is missing or is not
a frontend's (the folder is left as it is, so a finished one stays finished) and when it does not match `awst.json` and
`options.json`; with status 3 and `Backend artifact validation failed: ...`, as in a full run, when a backend artifact
is missing, empty or invalid. After a mismatch or a failed validation the manifest is still the frontend's.
`puya-sol.log` is not written.

## Solidity semantics

### `--codegen <pipeline>`

**What it does**: chooses which solc code generator's semantics the program follows: `via-ir` (default) or
`legacy`. It sets evaluation order, constructor and state-variable initializer order, and modifier lowering.
Under `legacy`, as solc's legacy pipeline does:

- a modifier that runs the body more than once (several `_`, or `_` in a loop) runs it over the function's own
  parameters and results, so a run finds the values the previous one left; under `via-ir` every run gets the original
  parameter values and default results. On both, a write through a memory parameter or result is seen by the next run;
- the arguments of an internal function attached to a type (`x.f(...)`) run before the value it is called on;
- the indexed arguments of an `emit` run before the others, from the last to the first, and each one's value is
  taken where it runs: an indexed array, struct, string or byte string is hashed there, before the other arguments
  run. Under `via-ir` the arguments run in source order and are hashed and encoded after all of them;
- a calldata parameter of a value-type array is still validated on its copy to memory (solc's legacy code copies it
  unchecked), and `pragma abicoder v1` sources are decoded as ABI coder v2, so dirty values revert
  ([wire conventions](../evm/wire-conventions.md));
- the result of `unchecked` arithmetic, `~`, `<<`, a narrowing conversion and `wrap`/`unwrap` of a user-defined
  value type on a narrow value has no bits outside its type, as via-IR's (legacy's can, which only inline assembly
  reads); see [constructors, calls and other differences](../evm/other-entries.md);
- a `push` onto a storage array whose length word already holds 2^64 or more (set in inline assembly) increments the
  length and writes the element, as solc's legacy code does; the via-IR pipeline panics (0x41) first;
- a `delete` or `pop` of a storage struct keeps the bytes of a packed word that no member owns (visible only through
  inline assembly), as solc's legacy code does; the via-IR pipeline zeroes every word that holds a member. Both leave
  a mapping member's root word alone, and both zero whole words when an array copy clears the elements past the new
  length.

**When to use it**: pass the pipeline the source is normally compiled and tested with (`viaIR: true` in Foundry or
Hardhat means `via-ir`).

**Example**:

```bash
build/puya-sol --source src/Legacy.sol --codegen legacy --puya-path puya/.venv/bin/puya
```

**Interactions and constraints**: another value is a usage error (`Error: --codegen expects via-ir or legacy; got 'x'`).

### `--revert-strings <mode>`

**What it does**: `default` or `strip`, as solc's option. Without stripping, a `require(cond, "reason")` or
`revert("reason")` logs an `Error(string)` payload (selector `0x08c379a0`, then the ABI-encoded string) before the
program fails. With `strip` the string reasons are dropped: the call fails with no revert data, and the shared
`__puyasol_error_string` helper is not emitted. Custom errors (`revert E(...)`, `require(cond, E(...))`) and the
`Panic(0x01)` of `assert` keep their payloads.

**When to use it**: to match a deployment compiled with `--revert-strings strip`, or to save the bytes of reason
strings.

**Example**:

```bash
build/puya-sol --source src/Vault.sol --revert-strings strip --puya-path puya/.venv/bin/puya
```

**Interactions and constraints**: the same under both `--codegen` pipelines, as in solc: only string reasons are
dropped; custom errors (`revert E(...)`, `require(cond, E(...))`) keep their payload. See
[wire conventions](../evm/wire-conventions.md#panic-codes).

### `--evm-version <name>`

**What it does**: sets solc's EVM version for parsing and type checking: `homestead` to `osaka` (default `osaka`,
solc's default). It decides which builtins and opcodes the source may use, as in solc: from `osaka` on, `clz` is
an instruction, so no Yul name.

**When to use it**: pass the version the project targets when it differs from `osaka`.

**Example**:

```bash
build/puya-sol --source src/Old.sol --evm-version paris --puya-path puya/.venv/bin/puya
```

**Interactions and constraints**: an unknown name stops the run with
`error: Unknown EVM version 'x' (expected a solc-supported name)`, and so does a version solc calls experimental
(`amsterdam`, `@future`), which solc's own command line accepts only with `--experimental`:
`error: EVM version 'amsterdam' is experimental: solc selects it only in experimental mode, which puya-sol does
not have (the latest version is osaka)`. It does not change the AVM program version (`options.json` always
targets AVM 13).

## ABI and wire format

### `--contract-abi <mode>`

**What it does**: chooses the application's call interface, the "profile".

- `arc4` (default): each public or external function is an ARC-4 method, its arguments ARC-4 encoded one per
  application argument, its result in the ARC-4 return log, all described by `<Contract>.arc56.json`. A Solidity
  `address` is the 32-byte Algorand account. `receive()` answers a bare application call (no arguments) and
  `fallback()` an unmatched selector, with the application arguments joined as its data; neither is an ARC-4
  method.
- `evm`: a call carries the 4-byte keccak selector in `ApplicationArgs[0]` and one EVM ABI body in
  `ApplicationArgs[1]`; results are EVM ABI data in the return log. A Solidity `address` is 160 bits, so storage
  packing, `keccak256` and EIP-712 hashes match EVM. `msg.sender` is normalized to the same 160-bit namespace.
  The lifecycle routes (`__postInit(...)`, `__provisionChildProg(...)`) are EVM routes too; their signatures,
  selectors and the completion each call needs (`NoOp` or `UpdateApplication`) are written to
  `artifact-manifest.json` under `lifecycle`, since ARC-56 does not describe them. The contract's own functions,
  events and errors are described by its JSON ABI, which [`--output-evm-abi`](#--output-evm-abi) writes.

`abi.encode*` and `abi.decode` are EVM ABI operations in both profiles.

**When to use it**: `arc4` for contracts called by Algorand clients; `evm` for ports that must keep Solidity's ABI,
storage hashes and 160-bit identities (replays against EVM, cross-chain callers).

**Example**:

```bash
build/puya-sol --source src/Pool.sol --contract-abi evm --puya-path puya/.venv/bin/puya
```

**Interactions and constraints**: `evm` implies `--evm-selectors`. `--evm-calldata-routes` applies to `arc4` only.
`evm` uses the xchain account model: an address is an Ethereum identity or an application's address, never an
Algorand account cut to 160 bits ([address identity](../evm/address-identity-evm.md)); `--xchain-template` requires
`evm`. In `arc4`, `uint160(addr)`, `bytes20(addr)`, `abi.encodePacked(addr)` and an
address packed beside other fields in one storage slot are compile errors
([address width](../evm/address-width.md)). An invalid value is a usage error
(`Error: --contract-abi expects arc4 or evm; got 'x'`). See [choosing an ABI profile](../getting-started/compiling.md#choosing-an-abi-profile).

### `--events <mode>`

**What it does**: chooses what `emit` logs.

- `arc28` (default): an ARC-28 event, the 4-byte SHA-512/256 selector of the event signature followed by the
  ARC-4-encoded fields, with `indexed` ignored. Under the ARC-4 profile ARC-56 lists these events; under
  `--contract-abi evm` the ARC-56 file lists neither methods nor events.
- `evm`: solc's event log as one AVM log, in the Yul `log0`-`log4` layout: topic0 (the keccak of the signature,
  absent for anonymous events), one topic per indexed parameter (its ABI word; the keccak of a string or bytes, or
  of the in-place encoding of an array or struct), then the ABI encoding of the other parameters. ARC-56 does not describe these logs.

**When to use it**: `evm` when off-chain consumers decode EVM logs (indexers ported from EVM, replays that compare
logs); otherwise keep `arc28`.

**Example**:

```bash
build/puya-sol --source src/Token.sol --contract-abi evm --events evm --puya-path puya/.venv/bin/puya
```

**Interactions and constraints**: available in both profiles. `evm` costs about 46 bytes per event, mostly the 32-byte
topic0. Under `evm` an indexed array or struct logs the keccak of solc's in-place encoding, nested dynamic data
included (`string[] indexed`). Another value stops the run with `error: --events must be arc28 or evm`. See [wire conventions](../evm/wire-conventions.md).

### `--evm-selectors`

**What it does**: makes the values Solidity code observes use solc's keccak selectors: `f.selector`, event selectors,
`type(I).interfaceId`, `msg.sig`, and the selector of external function pointers that pass through `abi.*`. In the ARC-4 profile without it, `f.selector` is the ARC-4 selector and `type(IERC165).interfaceId` is
`0x4e22a3ba` instead of `0x01ffc9a7`. ARC-4 methods are still routed by their ARC-4 selectors.

**When to use it**: ARC-4 contracts that compare against hard-coded EVM interface IDs or selectors (ERC-165
`supportsInterface` with OpenZeppelin constants), or that round-trip external function pointers through `abi.*`.

**Example**:

```bash
build/puya-sol --source src/NFT.sol --evm-selectors --puya-path puya/.venv/bin/puya
```

**Interactions and constraints**: implied by `--contract-abi evm`. External function pointers grow to carry both
identities: a pointer is `byte[16]` (application id, EVM selector, ARC-4 route selector) instead of `byte[12]`, so a
method that takes or returns one has a different ARC-4 signature and selector; in memory a pointer word holds the ARC-4
route selector in bytes 24..28 next to the EVM one. Without it, `abi.encode` and `abi.decode` of an external function
pointer in EVM ABI form are compile errors. Routing is otherwise unchanged: methods are still routed by their ARC-4
selectors, so ARC-4 overloads that collide still collide ([ARC-4 overloads](../evm/arc4-overloads.md)).
See [selectors and interface IDs](../evm/arc4-selectors.md).

### `--evm-calldata-routes`

**What it does**: in the ARC-4 profile, mounts an EVM route for every method ahead of the ARC-4 router: a call whose
arguments are `[keccak selector, EVM ABI body]` runs the method and answers in EVM ABI, and a Yul `return(p, s)` in
the method answers with the bytes it returns. The route of a method whose types cannot travel as EVM ABI (an external
function pointer among them) rejects the call; its ARC-4 route still serves it. Calls in ARC-4 form fall through to the
unchanged ARC-4 router, and ARC-56 still describes the ARC-4 methods.

**When to use it**: when EVM-style low-level callers reach an ARC-4 contract: `target.call(abi.encodeWithSignature(...))`,
`abi.encodeWithSelector`, raw bytes, or OpenZeppelin's `Address.functionCall`. Without the routes such a call
matches no method: it runs the contract's `fallback()` if there is one, and is otherwise rejected, which aborts the
transaction. It is also how one contract serves ARC-56 clients and callers that send EVM calldata: the EVM profile
has no ARC-4 routes, and its ARC-56 file lists no methods.

**Example**:

```bash
build/puya-sol --source src/Callee.sol --evm-calldata-routes --puya-path puya/.venv/bin/puya
```

```solidity
// a caller compiled with puya-sol; reaches Callee only if Callee has EVM calldata routes
(bool ok, bytes memory ret) = callee.call(abi.encodeWithSignature("set(uint256)", 7));
```

**Interactions and constraints**: about 50-100 bytes per method. With `--contract-abi evm` it is an error:
`error: --evm-calldata-routes applies to --contract-abi arc4 (EVM-ABI contracts always take EVM calldata)`. The
routes validate every argument at entry, as the ARC-4 router does. The compiler turns the routes on by itself for the
program the delegate copies of an ARC-4 contract run, when its self-calls pass data the source does not name
([constructors, calls and other differences](../evm/other-entries.md)).

## Memory and storage

### `--evm-memory-slots <N>`

**What it does**: sets how many 4 KiB scratch slots hold Solidity memory: the top `N` slots, `256-N..255` (default 5,
20 KiB). Every application call zeroes these slots and writes `0x80` into the free-memory pointer. A static
allocation that cannot fit the arena is rejected at compile time.

**When to use it**: raise it when a contract needs more than 20 KiB of memory (large in-memory arrays, big ABI
encodings); lower it to free scratch slots for the backend.

**Example**:

```bash
build/puya-sol --source src/Batch.sol --evm-memory-slots 16 --puya-path puya/.venv/bin/puya
```

**Interactions and constraints**: `1` to `234` (936 KiB); outside the range:
`Error: --evm-memory-slots expects a value in [1, 234], got '0'`. Slots 0..21 are reserved for the compiler's own
state (call results, MSIZE, delegate context, the constructing flag, re-entry frames, group scratch, the transient flag).
More pages cost opcode budget to initialize on every call and leave fewer scratch slots to Puya. See the
[memory model](../internals/memory-model.md#the-arena).

**When a call runs out of memory**: memory is never freed during a call, as on the EVM, so a call that allocates more
than the arena holds fails at run time, in one of two ways. An allocation that does not fit (`new`, a memory struct
or array, a copy into memory) fails an assert: the node reports `assert failed pc=N`, and the assert's message,
`allocation exceeds modeled EVM memory`, is its comment in the TEAL and the entry for that pc in the ARC-56 source
information. A value that grows while it is encoded (`abi.encode*`, `bytes.concat`, `string.concat`) is written
before the free-memory pointer moves, and its write past the last slot fails with the AVM error
`invalid Scratch index 256`. Both mean the arena is exhausted: raise `--evm-memory-slots`.

### `--no-memory-promotion`

**What it does**: keeps every memory object in the scratch arena with solc's word geometry. By default the compiler
promotes an object to a stack value when size, alias and memory-observation analysis proves no code can tell the
difference (objects observed by inline assembly always stay in scratch). The flag disables promotion through the same
lowering pipeline, unnamed objects included.

**When to use it**: differential validation of the promotion analysis, or to isolate a suspected promotion bug.

**Example**:

```bash
build/puya-sol --source src/Lib.sol --no-memory-promotion --no-puya --output-dir /tmp/nopromo
```

**Interactions and constraints**: none. See the [memory model](../internals/memory-model.md).

### `--storage-hash <hash>`

**What it does**: chooses the hash that derives the storage slots of mapping entries and of dynamic array, `bytes`
and `string` data: `keccak` (default), solc's `keccak256(key . slot)` and `keccak256(slot)`, so slot numbers match
solc; or `sha256`, the same derivations with SHA-256. Compile-time slots are folded with the chosen hash too.

**When to use it**: `sha256` for contracts whose storage never has to match solc's slot numbers: it is about 95
opcodes cheaper per mapping key or array base. Keep `keccak` for anything that compares storage with EVM, reads slots
from outside, or runs behind a proxy with other implementations.

**Example**:

```bash
build/puya-sol --source src/Registry.sol --storage-hash sha256 --puya-path puya/.venv/bin/puya
```

**Interactions and constraints**: refused for a program whose assembly addresses a storage slot other than a
`.slot` of a variable or a number at which a state variable is declared: one it computes
(`error: <Contract>: --storage-hash sha256 cannot be used here: assembly addresses a computed storage slot, which
assumes keccak256-derived slots`), any other number, which can be a slot solc derives with keccak256
(`sload(keccak256(0))` written as its value; `... assembly addresses a storage slot that no state variable is
declared at, which may be a keccak256-derived slot`), and a slot passed as an argument that is not such a number
(`... assembly addresses a storage slot passed as an argument that is not a state variable's slot`). A delegate
copy works on its caller's storage, so a caller and its delegatecall targets (implementations behind one proxy,
linked libraries) must be built with the same hash: a `delegatecall` to a target built with the other one fails
(`delegatecall target was built with a different --storage-hash`). Another value is a usage error
(`Error: --storage-hash expects keccak or sha256; got 'x'`). See the [storage format](../internals/storage-format.md).

## Backend and opcode budget

### `--optimization-level <N>`

**What it does**: Puya's optimization level, `0`, `1` or `2` (default 2), written to `options.json` as
`optimization_level`.

**When to use it**: keep 2 for deployments. Lower levels help when reading generated TEAL or bisecting an optimizer
problem, and when the backend stops on an internal error (Puya's exit code 2, which puya-sol names in an `info` line):
level 1 skips the level-2 passes. A tuple assignment to a function's named results in a loop with a constant bound
(`for (uint256 i = 0; i < 3; i++) { (a, b) = (b + i, a ^ i); }` in
`function tup() external pure returns (uint256 a, uint256 b)`) meets a known fault of one of them,
`critical: could not preserve stack manipulations due to entire block deletion`, and compiles at level 1.

**Example**:

```bash
build/puya-sol --source src/Token.sol --optimization-level 0 --puya-path puya/.venv/bin/puya
```

**Interactions and constraints**: outside the range: `Error: --optimization-level expects a value in [0, 2], got '3'`.
A checked `uint64` `+`, `-`, `*` or `**` whose result is never used loses its overflow check, because Puya removes
the unused AVM operation and its trap: as an expression statement (`a + b;`) at level 2, as an unused local at
every level ([constructors, calls and other differences](../evm/other-entries.md)).

### `--ensure-budget <f:N>`

**What it does**: inserts Puya's `ensure_budget(N)` at the start of function `f`. When the remaining opcode budget is
below `N` (plus a margin of 10), the call submits op-up inner application calls until it is not. Those inner calls
have fee 0 (fee source "group credit"), so the outer transaction group must overpay its fees to cover them. For
`__postInit` the fee source is the application account: its op-up calls are paid from the application's balance,
which must be funded for them.

`f` is matched against:

- a bare name (`swap`): every overload of that name, at the start of each method that runs its body: the routed
  method, or the private subroutine the routed method decodes the arguments for and forwards to (that of every
  non-payable function under ARC-4), and the internal copy `super.swap()` calls;
- a signature (`swap(uint256,bool)`): one overload;
- a public state variable's getter, by name or signature;
- `fallback` and `receive`: those two functions (`fallback(bytes)` names a fallback with a parameter);
- `__postInit`: the deferred constructor.

**When to use it**: functions that run out of opcode budget (heavy hashing, big-number math, loops) when the caller
cannot add op-up transactions itself.

**Example**:

```bash
build/puya-sol --source src/Verifier.sol --ensure-budget 'verify(bytes,uint256[])':20000 \
  --ensure-budget __postInit:5000 --puya-path puya/.venv/bin/puya
```

**Interactions and constraints**: repeatable. The value is split at the last `:`; a value without one is a usage
error (`Error: --ensure-budget expects <function>:<budget>, got 'f'`), and so is a key given twice with two values
(`Error: --ensure-budget 'f' is given twice, with 3000 and 5000`). A name that matches nothing fails compilation:
`error: --ensure-budget 'g' matches no function or public getter (use a name or a signature such as f(uint256))`, and
so does one that names only functions of contracts that are not built (declared in an imported file and needed by no
program; give their file with `--source`). `__postInit` is the exception: it is accepted when no contract has a
deferred constructor, and then inserts nothing.
`N = 0` inserts nothing.

## EVM environment values

EVM-only environment values are never invented. These options supply them as compile-time constants; with one set,
the read compiles with the warning `[configured EVM environment: ...]` and needs no `--allow-divergence` token.

### `--evm-chain-id <N>`

**What it does**: `block.chainid` returns the constant `N` (a decimal uint256). Without it, `block.chainid` is the
network's `GenesisHash` read as a uint256, which needs `--allow-divergence block-chainid`.

**When to use it**: contracts whose chain ID feeds an EIP-712 domain, a signature or a replay check that must give a
known number.

**Example**:

```bash
build/puya-sol --source src/Permit.sol --contract-abi evm --evm-chain-id 1 --puya-path puya/.venv/bin/puya
```

**Interactions and constraints**: decimal digits only, at most `2^256 - 1`
(`Error: --evm-chain-id expects a decimal uint256, got '-1'`). A constant does not distinguish networks: the same
program reports the same chain ID on MainNet and TestNet.

### `--evm-block-gas-limit <N>`

**What it does**: `block.gaslimit` returns the constant `N` (a decimal uint256). Without it, `block.gaslimit` is
`GroupSize x 700` (the group's pooled app-call budget when every transaction in it is an app call), which needs
`--allow-divergence block-gaslimit`.

**When to use it**: sources that read `block.gaslimit` and expect an EVM-sized number.

**Example**:

```bash
build/puya-sol --source src/Batcher.sol --evm-block-gas-limit 30000000 --puya-path puya/.venv/bin/puya
```

**Interactions and constraints**: same value rules as `--evm-chain-id`.

### `--evm-coinbase <addr>`

**What it does**: `block.coinbase`, and `coinbase()` in assembly, return this 20-byte address. Without it they
return the zero address, which needs `--allow-divergence block-coinbase`: the AVM exposes no proposer for the block a
transaction is in (`block BlkProposer` reads only earlier blocks).

**When to use it**: for sources that read `block.coinbase` and expect a fixed address.

**Example**:

```bash
build/puya-sol --source src/Tip.sol --evm-coinbase 0x0000000000000000000000000000000000000001 \
  --puya-path puya/.venv/bin/puya
```

**Interactions and constraints**: exactly 40 hex digits, `0x` optional
(`Error: --evm-coinbase expects 20 bytes as 40 hex digits (optional 0x prefix), got '0x12'`). Under
`--contract-abi arc4` the address is 12 zero bytes followed by the 20 given bytes, and the compile warns that it
names a keyless account (unless the value is an application's address, below 2^64).

## Acknowledging divergences

### `--allow-divergence <name>`

**What it does**: accepts one named non-EVM lowering. Without the token, the feature is a compile error of the form
`[unapproved EVM divergence: <feature>] <explanation>. Compilation is fail-closed; pass --allow-divergence <name> to
acknowledge this behavior.` (for `delegatecall` it ends `--allow-divergence delegatecall compiles it anyway, and the
program then fails when it reaches it.`). With the token the same lowering compiles and nothing is printed: the line
`[allowed AVM adaptation: ...] ... Explicitly enabled by --allow-divergence <name>.`
(`[allowed runtime-unsupported EVM feature: ...]` for `delegatecall`) is a `note` in `puya-sol.log`, printed with
`--log-level debug`. The token changes no generated code: it only accepts the lowering.

Three names (`staticcall`, `msg-value-units`, `call-gas`) are accepted without the token: they compile with a warning
that ends `--allow-divergence <name> acknowledges it.`, and the token turns the warning into the same kind of `note`.
A value set by `--evm-chain-id`, `--evm-block-gas-limit` or `--evm-coinbase` behaves the same way: each read warns
`[configured EVM environment: ...] ...` until its token (`block-chainid`, `block-gaslimit`, `block-coinbase`) is
passed.

**When to use it**: once per behaviour the contract's correctness does not depend on, after reading the entry below.
There is no catch-all.

**Example**:

```bash
build/puya-sol --source src/Vault.sol --allow-divergence try-catch \
  --allow-divergence low-level-call-outcome --puya-path puya/.venv/bin/puya
```

**Interactions and constraints**: repeatable. An unknown name is a usage error that lists the valid names:
`Error: --allow-divergence does not recognize 'x'. Valid names: block-chainid, block-difficulty, block-basefee,
block-blobbasefee, block-gaslimit, block-prevrandao, block-coinbase, tx-gasprice, address-balance-units,
msg-value-units, gasleft, staticcall, delegatecall, low-level-call-outcome, try-catch, call-gas`. Some features are
errors whatever the flags (`tx.origin`, `blockhash()`, `blobhash()`, `type(C).creationCode` and `runtimeCode`,
`new C{salt: ...}`, assembly `return`/`stop` during construction; assembly `return`/`stop` or memory access in a
public library function run without `--link-library`). `address(L)` of a library is an error unless the program
is built with `--delegatable` or `--delegate-calls`, where it is the library's application.
See [compiler enforcement](../evm/compiler-enforcement.md).

The names:

- `block-chainid`: `block.chainid` compiles to the network's `GenesisHash` read as a uint256. Without the token it is
  an error unless `--evm-chain-id` is set.
- `block-difficulty`: `block.difficulty` (post-Paris the same opcode as `prevrandao`) compiles to the Algorand block
  seed of round `FirstValid - 1`; a transaction whose `FirstValid` is 0 or 1 fails. The seed is known in advance and
  caller-selectable: not secure randomness. Without the token it is an error.
- `block-prevrandao`: `block.prevrandao`, the same seed as `block-difficulty`. Without the token it is an error.
- `block-basefee`: `block.basefee` compiles to zero (the AVM has no EIP-1559 base fee). Without the token it is an
  error.
- `block-blobbasefee`: `block.blobbasefee` compiles to zero (no blob fee market). Without the token it is an error.
- `block-gaslimit`: `block.gaslimit` compiles to `GroupSize x 700` (the group's pooled app-call opcode budget when every
  transaction in it is an app call),
  constant within one execution. In a self-call or delegate copy it is the inner group's (700). Without the token it
  is an error unless `--evm-block-gas-limit` is set.
- `block-coinbase`: `block.coinbase`, and `coinbase()` in assembly, compile to the zero address (the AVM exposes no
  proposer for the current block). Without the token it is an error unless `--evm-coinbase` is set.
- `tx-gasprice`: `tx.gasprice` compiles to the transaction's `Fee` in microAlgos; in a self-call or delegate copy, the
  inner call's (0). See [constructors, calls and other differences](../evm/other-entries.md). Without the token it is an error.
- `address-balance-units`: `address.balance` (including `address(this).balance`) returns microAlgos rather than wei.
  Without the token it is an error.
- `gasleft`: `gasleft()` compiles to the remaining AVM opcode budget (`OpcodeBudget`). Without the token it is an
  error.
- `staticcall`: not required. `.staticcall()`, typed `view`/`pure` external calls and Yul `staticcall` compile with a
  warning, because ordinary inner application calls do not enforce read-only execution. The token silences the
  warning.
- `msg-value-units`: not required. `msg.value` (`callvalue()` in assembly) is the grouped payment's microAlgos rather
  than wei, and compiles with a warning. The token silences the warning.
- `call-gas`: not required. The `gas` option of a call (`t.f{gas: g}()`, `t.call{gas: g}(...)`) and the gas operand
  of a Yul call when it is not `gas()` are evaluated and ignored, with a warning. The token silences the warning.
- `delegatecall`: `address.delegatecall` (Solidity or Yul) compiles to a deliberate failure when reached, not to
  foreign code execution. Without the token it is an error. `--delegate-calls` emulates `delegatecall` instead; there a
  delegated call still needs `low-level-call-outcome`.
- `low-level-call-outcome`: a low-level call (`t.call`, `t.staticcall`, Yul `call`/`staticcall`, low-level
  self-calls, `send`) submits a real inner transaction and returns `true` only after it succeeds; a rejected inner
  transaction aborts the whole call, so `false` never comes back. Without the token it is an error.
- `try-catch`: `try`/`catch` compiles with its `catch` clauses dropped: a failed inner transaction aborts the outer
  transaction, so only the success path runs. Without the token it is an error.

## Cross-chain accounts (EVM profile)

### `--xchain-template <hex>`

**What it does**: replaces the LogicSig template of the xchain account model
(github.com/algorandfoundation/xchain-accounts), which every EVM-profile program uses. The value is the assembled
bytecode of a LogicSig template containing a 20-byte owner placeholder. Without the option the template is
xchain-accounts' `AlgoXEvmLsig` at commit `ce3e1f4` (an Ethereum key signs each transaction's EIP-712 digest; see
[address identity](../evm/address-identity-evm.md#the-xchain-account-model)). Each EVM identity `E` owns the LogicSig
account `A(E) = sha512_256("Program" || template with E spliced at the placeholder)`. In the compiled program:

- native value sent to a 160-bit identity pays `A(E)`, derived on chain (no registry);
- the balance, minimum-balance and asset reads of a 160-bit identity (`.balance`, Yul `balance`, `Account.balance`,
  `Account.minBalance`, `Asset.balance`) and asset transfers to it name `A(E)` too, so a read sees what was paid;
- a caller that is `A(E)` may claim its owner with a note that starts with `xchain:b` and the 20 owner bytes; the
  program checks, before anything else runs, that the derived address equals `Txn.Sender` (a false claim fails the
  call), and `msg.sender` becomes `E`. For a caller that is neither such an account nor an application, reading
  `msg.sender` reverts.

**When to use it**: to build against another template, such as a test template that approves every transaction.
Changing the template moves every user's `A(E)`.

**Example**:

```bash
build/puya-sol --source src/Vault.sol --contract-abi evm \
  --xchain-template "$(xxd -p -c0 xchain_template.bin)" --puya-path puya/.venv/bin/puya
```

**Interactions and constraints**:

- Requires `--contract-abi evm`: `error: --xchain-template requires --contract-abi evm (the xchain account model
  lives in the 160-bit namespace)`.
- An even number of hex digits, `0x` optional; the placeholder must occur exactly once
  (`error: --xchain-template must contain the owner placeholder exactly once`).
- The template must be a version 12 (or lower) program; a version 13+ template is refused (`error: --xchain-template
  is a version 13 program; assemble the LogicSig template as version 12 or lower ...`), because from version 13 the
  node rejects a LogicSig whose program hash is an Ed25519 point, about half of all owners.
- The derived addresses are the exact program hash: the template must be pinned, and changing it moves every
  account. The compiler does not check what a given template approves.

See [address identity](../evm/address-identity-evm.md).

### `--xchain-placeholder <hex>`

**What it does**: names the 20-byte owner placeholder inside a `--xchain-template` template (default `ee` repeated
20 times; the default template uses it). The compiler splits the template around it into the prefix and suffix used
for `A(E)`.

**When to use it**: when the template was assembled with a different placeholder.

**Example**:

```bash
build/puya-sol --source src/Vault.sol --contract-abi evm --xchain-template "$TEMPLATE_HEX" \
  --xchain-placeholder 0x1111111111111111111111111111111111111111 --puya-path puya/.venv/bin/puya
```

**Interactions and constraints**: exactly 40 hex digits. Without `--xchain-template`, a placeholder other than the default is an error:
`error: --xchain-placeholder requires --xchain-template`.

## Contract creation and size

### `--child-programs-via-box`

**What it does**: changes how `new C(...)` gets the child's approval program. By default the child's compiled
program is embedded in the parent's bytecode as up to four 4 KiB page constants. With the flag the parent reads it at
run time from its own box `__cp_<C>`, page by page, straight into the create transaction. The parent gains a
creator-only `__provisionChildProg(name, total, offset, chunk)` method with which the deployer writes the box in
chunks. The manifest lists the children read from boxes under `childPrograms`; each box takes the child's
`<C>.approval.bin`, whose SHA-256 the manifest also records.

**Who can change the children's code**: `new C()` creates whatever program the box holds when it runs. On the EVM a
factory's children run code fixed when the factory was deployed; here they run code fixed once nobody can write the
box any more. Whether that holds is visible on chain, and a deployer or an auditor checks it as an owner key on the
EVM:

1. The program: its only write to `__cp_<C>` is `__provisionChildProg`, which only the creator account can call.
2. The creator account: rekeyed to the application (its auth address is the application's address), nobody can call
   `__provisionChildProg` again, so every child runs the program the box holds. Otherwise whoever controls the
   creator account can replace a child's program, and every contract created afterwards runs it.
3. Family access: other applications of the same creator can write the boxes when the parent allows it
   (`AppFamilyBoxAccess`, which a `--delegatable` program that creates delegate copies turns on). Then the creator
   account must also have created
   no other application.
4. The boxes: their content is the compiled `<C>.approval.bin` (the manifest's SHA-256).

To fix the children's code, provision the boxes, then rekey the creator account to the application.

**When to use it**: when the parent together with the embedded children exceeds the 16 KiB program limit but the
parent alone fits.

**Example**:

```bash
build/puya-sol --source src/Factory.sol --child-programs-via-box --puya-path puya/.venv/bin/puya
```

**Interactions and constraints**: only children created in `__postInit` or later can use it, since the box cannot
exist before the application does. The parent's escrow holds the box's minimum balance, and the box must be
provisioned before the first `new`. The box is `__cp_<C>`, cut where that is not a usable box name, with a
warning that names the box to provision: to its first 64 bytes when it is longer than a box name (a contract name
of 60 bytes or more), and one byte shorter when it is 32 bytes, the length of a storage-slot key (a contract name of
27 bytes, such as `TransparentUpgradeableProxy`, goes in `__cp_TransparentUpgradeableProx`). Two children of one
program whose boxes would be the same are a compile error (`--child-programs-via-box: A and B share the box key
...; rename one`). Only a contract that no other compiled contract creates reads its children from boxes: a contract
created with `new` embeds the programs of the contracts it creates itself, since only its creator could fill its
boxes, and must fit 16 KiB with them; the manifest lists only the children read from boxes. Under
`--delegatable`, a contract created with `new` by a contract that reads it from a box publishes the full program it
was created from, and its delegate copies run that program. Every other contract is built as without the flag: its
delegate box holds its runtime-only program, and a copy made from its full program is not a delegate copy. See [costs the escrow pays](../evm/costs-the-escrow-pays.md).

### `--creation-runtime-separation`

**What it does**: a contract whose constructor is deferred to `__postInit` is built as two programs, as solc builds
creation code and runtime code. `<C>` is its creation program: it answers the creation call and the
deferred-constructor route `__postInit` and has no other route. `<C>__runtime` is its runtime
program: the program without the creation, constructor and `__postInit` paths. `__postInit` must then be an
`UpdateApplication` call that carries `<C>__runtime`: the creation program runs the constructor and approves, and the
application runs the runtime program from the next call on. A `NoOp` call of `__postInit` is refused, so construction
cannot finish without the installation.

Each program holds the code solc puts in the matching object. The creation program is analysed over solc's creation
call graph: the constructor, the state-variable initializers and base-constructor arguments, and what they call; it
holds none of the interface functions the constructor does not call. The runtime program is analysed over solc's
deployed call graph: the functions of the interface, what they call, and the internal functions the constructor
could have stored as pointers (with those of a public library function the constructor calls, which this compiler
lowers into the program). A function that only the constructor calls is not in the runtime program, and assembly
that only one program runs does not decide how the other keeps its memory.

**When to use it**: when a contract with a deferred constructor is over the 16 KiB program limit, or close to it.
Neither program carries the other's code: the runtime program has no constructor, nothing only the constructor
calls, and no gate that waits for the constructor; the creation program has none of the contract's functions that
its constructor does not call. Over the project's test contracts no runtime program was larger than the one
program the contract has without the option (the runtime programs were 3.6% to 5.7% smaller in total), and no call
cost more opcodes.

**Example**:

```bash
build/puya-sol --source src/Token.sol --creation-runtime-separation --puya-path puya/.venv/bin/puya --output-dir /tmp/separated
```

Deployment: create the application with `Token.approval.bin` and enough extra pages for the larger of the two
programs, fund it, then send `__postInit(...)` with `OnCompletion = UpdateApplication`, `Token__runtime.approval.bin`
as the approval program and the clear program. The outputs state the kind of call: under the ARC-4 profile the ARC-56
of `Token` lists `__postInit` with the call action `UpdateApplication`; under the EVM profile the route's entry in
`artifact-manifest.json` under `lifecycle` has `"completion": "UpdateApplication"`.

Under the ARC-4 profile the description is split over two files. `Token.arc56.json` describes the creation program:
`__postInit` and nothing else. `Token__runtime.arc56.json` describes the runtime program: the contract's methods,
which clients call. Each declares its own state schema, and an application's schema is fixed when it is created, so
create it with the larger of the two values for each of global integers and global byte slices.

> **A wrong `__postInit` call leaves the application unusable for good.** The creation program does not check which
> program the call installs. If the call carries `Token.approval.bin`, the creation program itself (what a client
> built from `Token.arc56.json` sends, since that spec describes the creation program), it succeeds: the constructor
> is finished and the creation program stays installed. From then on every call fails: a call to any method, `__postInit`
> again with the right program ("constructor already finished"), an update and a delete. The application cannot be
> repaired or deleted, so its escrow's balance and the creator's minimum balance for it stay locked. Build the
> `__postInit` call from `Token__runtime`'s files, and check the program the call carries before sending it.

**Interactions and constraints**: the call is the creator's, as `__postInit` always is. The option leaves as they are:
a contract whose constructor is not deferred, a delegatable contract (one that calls itself, built under
`--self-calls`, included), every contract
under `--child-programs-via-box`, a contract that a compiled contract creates with `new`, libraries and logic
signatures.

## Delegate calls and libraries

### `--delegatable`

**What it does**: makes every contract a possible target of a `delegatecall`. For each contract `C` the compiler
also emits `C__runtime`, the runtime-only program (no constructor or creation path, analysed over solc's deployed
call graph as the runtime program of `--creation-runtime-separation` is), which is what delegate copies run. At
deployment the program is published into the application's `__cp_$delegate` box (through `__provisionChildProg`),
which other applications can read, and the creator account is rekeyed to the application, which fixes the published
program: a caller does not check that rekey, so until it is done the holder of the creator's key can replace the
program ([what a verifier checks](../getting-started/deploying.md)). A caller built with [`--delegate-calls`](#--delegate-calls) runs a `delegatecall` to such a target in a
transient copy of that program, against the caller's own storage, escrow and message context.

**When to use it**: for implementation contracts (behind ERC-1967, UUPS and beacon proxies), libraries that
`--link-library` calls, and any contract that other contracts delegatecall.

**Example**:

```bash
build/puya-sol --source src/Impl.sol --delegatable --puya-path puya/.venv/bin/puya
```

**Interactions and constraints**: a target makes no delegatecall itself: a `delegatecall` in its code needs
`--delegate-calls` too, and a contract that calls itself (`this.f()`) needs both options or
[`--self-calls`](#--self-calls). A target keeps family box access off, so no other application of its creator can
write its boxes or the program it publishes, and it takes any creator. `--delegatable-children` requires it.
`--delegate-routes` is described for use with it, though the compiler does not check that. See
[calls and delegate copies](../internals/calls-and-delegation.md) and
[constructors, calls and other differences](../evm/other-entries.md).

### `--delegate-calls`

**What it does**: lets every contract make delegatecalls (`address.delegatecall`, Yul `delegatecall`, and the calls
`--link-library` sends to a deployed library). A `delegatecall` to a target built with
[`--delegatable`](#--delegatable):

1. reads the target's `__cp_$delegate` box and checks the target was built with the same `--storage-hash`;
2. has the family creator create a transient copy from that program (the escrow tops up the creator's minimum
   balance if short);
3. calls the copy with a verified context envelope in the Note (storage app, code app, `msg.sender`, `msg.value`), so
   it runs the target's code against the caller's storage boxes, escrow and message context;
4. deletes the copy afterwards.

A contract that delegates turns on family box access, so that its copies (applications of the same creator) reach its
boxes, and must be created by a fresh creator that is then rekeyed to it. It publishes nothing. An application the creator makes
before that rekey stays in the family and can write the contract's boxes: deployers and auditors check that the
creator account created this application alone ([deploying](../getting-started/deploying.md)).

**When to use it**: proxies (ERC-1967, UUPS, beacon) and any contract that delegates to implementation code.

**Example**:

```bash
build/puya-sol --source src/Proxy.sol --source src/Impl.sol --import-path src \
  --contract-abi evm --delegatable --delegate-calls --allow-divergence low-level-call-outcome \
  --puya-path puya/.venv/bin/puya
```

**Interactions and constraints**: without it a `delegatecall` is an error (or, with `--allow-divergence delegatecall`,
a call that fails when it is reached). A failing delegated copy aborts the transaction instead of returning `false`,
so `delegatecall` still needs `--allow-divergence low-level-call-outcome`. Each call creates and deletes an
application (see `--reuse-delegate-copies`), needs box references for the storage it touches plus the program box,
and inner calls nest at most 8 deep. Events the delegated code emits are logged by the copy's inner transaction. A
child that `new` creates gets a creator account of its own, rekeyed to it, when its code delegates or calls itself
(or with `--delegatable-children`). `--link-library` requires it and `--delegatable`; `--reuse-delegate-copies` is
described for use with it, though the compiler does not check that.

### `--self-calls`

**What it does**: builds a contract that calls itself as `--delegatable` and `--delegate-calls` build it, and leaves
every other contract of the compilation as it is. A call of a contract to itself is `this.f()`, `this.x()`, `address(this).call` or
`staticcall`, `payable(address(this)).transfer` or `send`, and a call through an external function pointer in a
contract that takes one of its own functions as a value (`this.f`). An AVM application cannot call itself, so each
such call runs in a transient copy of the contract's runtime program (`<C>__runtime`), on the contract's storage and
escrow, with `msg.sender == address(this)`.

Without `--self-calls`, or `--delegatable` with `--delegate-calls`, a contract that calls itself is a compile error at
the call:

```
src/Vault.sol:12 error: contract `Vault` calls itself here, which an AVM application cannot do. With --self-calls
the call runs in a transient copy of the program and the contract is deployed differently (see --self-calls in the
options reference). An internal call (`f()` for `this.f()`) needs no option
```

With the option, the run names each contract it builds this way:

```
src/Vault.sol:12 info: contract `Vault` calls itself: --self-calls builds it with delegate copies
```

**When to use it**: when the contract needs an external call to itself: the callee takes `calldata` parameters, the
code checks `msg.sender == address(this)`, or it makes a low-level `address(this).call`. An internal call (`f()` for
`this.f()`) needs no option, no copy and no inner transaction.

**Example**:

```bash
build/puya-sol --source src/Vault.sol --self-calls --puya-path puya/.venv/bin/puya
```

**Interactions and constraints**: the contract is deployed as a delegatable one. Its creator is an account that has
created no other application; after the create transaction the deployer publishes `<C>__runtime` into the
application's `__cp_$delegate` box (through `__provisionChildProg`), rekeys the creator to the application and then
calls `__postInit`. n self-calls of one transaction cost n + 2 inner transactions, and each needs the box references
of the storage it touches plus the program box. `--creation-runtime-separation` leaves such a contract as one
program. The option changes no program of a contract that does not call itself, and `--delegatable` with
`--delegate-calls` includes it. A
call through an interface value that holds `this` is not a call the compiler sees: it aborts at run time with or
without the option. See [constructors, calls and other differences](../evm/other-entries.md) for how self-calls behave.

### `--delegatable-children`

**What it does**: every contract created with `new` gets its own creator and publishes its program, so it can be a
`delegatecall` target. Without it only children whose own code delegates do.

**When to use it**: factories whose children are used as implementations behind proxies.

**Example**:

```bash
build/puya-sol --source src/Factory.sol --delegatable --delegatable-children --puya-path puya/.venv/bin/puya
```

**Interactions and constraints**: requires `--delegatable`: `error: --delegatable-children requires --delegatable`.

### `--link-library <name>`

**What it does**: calls to library `<name>`'s public and external functions (`pure` and `view` included) become
DELEGATECALLs to the library's deployed application, as solc links libraries, instead of being inlined as
subroutines. The library's application id is the template variable `TMPL_LIB_<name>` (declared in `options.json`),
set by the deployer. Each call runs a delegate copy of the library's published program against the caller's storage
and context; storage references cross the call as their slots. The library's internal functions, and the public
ones they call by name, are still compiled into the caller, as solc compiles them; the public functions the caller
only calls through the library are not.

**When to use it**: when inlining a large library pushes a contract over the 16 KiB program limit, or when the
library's own `msg.sig`/`msg.data` must match EVM.

**Example**:

```bash
build/puya-sol --source src/Pool.sol --delegatable --delegate-calls --link-library TickMath --link-library SwapMath \
  --puya-path puya/.venv/bin/puya
```

**Interactions and constraints**: repeatable. Requires `--delegatable`, which makes the library a delegatecall
target, and `--delegate-calls`, with which its callers delegate to it (`error: --link-library requires --delegatable
(the library is a delegatecall target) and --delegate-calls (its callers delegate to it)`). A name that is no library of the compilation fails: `error: --link-library 'Foo' names no library in
the compiled sources`. A storage reference crosses the call as its slot, and the slot alone names the page box, so the
library reads and writes the caller's words ([storage format](../internals/storage-format.md)). Every call pays the
delegate-copy cost; `--reuse-delegate-copies` reduces it for repeated calls. A linked call is an application call:
each argument travels in at most 4,096 bytes (one EVM ABI body under `--contract-abi evm`, one ARC-4 value per
argument under ARC-4) and its results come back in the library's log, at most 1,024 bytes with the 4-byte return
prefix. A call whose argument or result types have an encoded size known to be over a limit is a compile error; under
the EVM profile the library checks a result whose size is known only at run time before it logs it ("a library
result over 1,020 bytes cannot return from a linked library call"). A library run in place has neither limit.

### `--delegate-routes`

**What it does**: a delegate copy runs the program box its target names for the call's selector instead of always
`__cp_$delegate`: the target's box `"__cp_r" ++ selector` holds the name of a program box, and when it is absent the
copy uses `__cp_$delegate`. `__provisionChildProg` then also accepts every `__cp_$delegate...` program box and the
route boxes.

**When to use it**: a target too large for one program publishes several programs over one storage layout, each
serving some selectors. puya-sol does not split contracts, so it never produces such a set of programs: the
deployer builds them and writes the boxes.

**Example**:

```bash
build/puya-sol --source src/Proxy.sol --delegatable --delegate-routes --puya-path puya/.venv/bin/puya
```

**Interactions and constraints**: meant for `--delegatable` builds (not checked).

### `--reuse-delegate-copies`

**What it does**: a DELEGATECALL keeps the copy it created and records it in a box of the storage application,
`"__dlgc" ++ itob(code) ++ itob(slot)`, where `code` is the target application and `slot` numbers the copies of it
running at once (a nested DELEGATECALL to the same target takes the next slot); under `--delegate-routes` the call's
4-byte selector comes before the slot. The box holds the copy's id. A later call to the same target from the same
storage application reuses the copy of the first slot that is not running instead of creating and deleting one, and a
recorded copy skips reading the target's program box.

**When to use it**: transactions that delegate many times (proxies called repeatedly, linked libraries in loops),
which would otherwise run out of inner transactions.

**Example**:

```bash
build/puya-sol --source src/Pool.sol --delegatable --delegate-calls --link-library TickMath --reuse-delegate-copies \
  --puya-path puya/.venv/bin/puya
```

**Interactions and constraints**: meant for `--delegate-calls` builds (not checked). Kept copies stay on chain between calls, so their minimum
balance stays held by the family creator account.

## Experimental

This is an unfinished prototype: do not use it for deployments. The compiler prints a warning on every run that uses
it.

### `--reentrant-calls`

**What it does**: lets re-entrant calls (A calls B, B calls A back) run, which the AVM otherwise rejects. A program
that can be re-entered runs each call back into it in a frame application of its own code, one per depth: A itself is
depth 0, its frames F1 to F8 the deeper ones. An application that calls out points its `__reentry` global at its frame
of the next depth, and every application call first follows that chain from the target to the first application that
is not calling out, which runs the call. A frame never writes another application's boxes: its storage writes go to
copy-on-write copies in its own boxes (indexed in `__ovx`), its reads resolve through the frames above it to the
original application, and each caller merges the frame below it when its call-out returns. Creating a contract with
`new` is a call-out too: its constructor can call back into the contract creating it, as a Uniswap V3 pool does to
read its parameters from its deployer. A frame sends as itself and
names A first in the call's applications: a callee built with this option takes it as A (`msg.sender`). Native value
a frame sends leaves A's escrow, which the application calling out lends to the frame for the call-out; `msg.value` of
a re-entered call is a payment to A's escrow right before it.

**When to use it**: research on contracts that rely on re-entrancy.

**Example**:

```bash
build/puya-sol --source src/A.sol --contract-abi evm --delegatable --delegate-calls --reentrant-calls --no-puya \
  --output-dir /tmp/reentry
```

**Interactions and constraints**: a program that can be re-entered must be delegatable (`--delegatable`, or a contract
that calls itself under `--self-calls`). It creates its frame applications through a reserved route of the EVM
calldata router: an application call whose only argument is `0xfffffffe` creates the next missing frame, one per
call (eight calls set up all eight). Until its first frame exists (in its constructor, for one) the program calls out
without a frame, and a call back into it during that call-out fails: the AVM refuses a call to an application already
on the call stack. The EVM profile always has that router; under the ARC-4 profile such a program needs
`--evm-calldata-routes`, and the compile fails without it. A program that is not delegatable cannot be re-entered;
it only routes its calls through the frames of the applications it calls, which is all a program that is never
re-entered needs.

Re-entry goes as deep as the AVM nests application calls: eight levels below the top-level call. A storage box a
re-entered frame writes holds at most 4,096 bytes, and a re-entered call that fails aborts the whole transaction. A
frame application holds a copy of every storage box it writes until its next session. It gets 1 Algo when it is set
up, takes what more its copies need from the application's escrow while it runs, and gives back what it holds above
that 1 Algo when it drops its old copies. The
run warns: `--reentrant-calls is EXPERIMENTAL and unfinished: storage boxes a re-entered frame writes are limited to
4096 bytes, and a failing re-entered call aborts the transaction.`

## Help

### `--help`

Prints the option list and exits with status 0, without compiling. `-h` does the same.

### `--version`

Prints the compiler's version, the solc it is built on and the commit of its build, and exits with status 0:

```text
puya-sol 0.1.0
solc: 0.8.39+commit.ce47f2c8.Linux.g++
commit: 63e157c0319c0c46a735eb17b4f08820fbb2ed61
```

The commit comes from `puya-sol-build-manifest.txt`, which the build writes beside the binary and `cmake --install`
puts under `share/puya-sol/`; the line is left out when that file is not there, and ends with
`(with uncommitted changes)` for a build of a modified tree. `artifact-manifest.json` records the same three under
`compiler`.
