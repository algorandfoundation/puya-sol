---
title: "Inline-Yul boundary"
description: "Which Yul operations compile and which are unsupported."
---

## In short

- Yul memory and storage operations, `mcopy`, `clz`, raw transient loads/stores, user functions and the recognized precompiles compile.
- `codesize`, `codecopy`, `extcodehash`, `extcodecopy`, `create`, `create2`, `callcode`, `selfdestruct`, `origin`, `blockhash` and `blobhash` are unsupported.
- Yul `delegatecall` is emulated under `--delegate-calls`; otherwise it is a compile error, or a failure when reached with `--allow-divergence delegatecall`.
- `return`/`stop` reachable during contract creation is a hard compile error; the check is conservative.

## Details

Yul memory/storage operations, `mcopy`, `clz` (with the appropriate EVM
version), raw transient loads/stores, user functions and the recognized
precompiles have lowerings.

Every reachable Yul function is one subroutine (Puya may still inline it) taking
and returning 256-bit words; unset returns are zero and `leave` returns them. A
function that can end the call (`return`/`stop`, directly or through a callee)
also returns `(halted, offset, size)`: Yul callers pass the halt up and the
enclosing Solidity frame finishes it. A function that reads calldata takes the
calldata blob as a hidden argument; a call to one that writes memory drops the
caller's known memory contents. Memory, returndata and transient storage stay
shared.

The remaining ordinary inline-Yul gaps are:

| Family | Current boundary |
|---|---|
| `codesize`, `codecopy`, `extcodehash`, `extcodecopy` | Exact EVM code inspection/copying is unsupported. Selected high-level native code queries have separate adaptations. |
| `create`, `create2` | Arbitrary EVM initcode is unsupported; known Solidity `new C(...)` has its existing native lowering. |
| `delegatecall`, `callcode` | Arbitrary foreign code execution in the caller's storage context is unsupported; `--delegate-calls` emulates `delegatecall`. Otherwise `delegatecall` follows `--allow-divergence delegatecall` like Solidity's: a compile error, or with the token a failure when reached. |
| `selfdestruct` | EVM lifecycle behavior is unsupported. |
| `origin`, `blockhash`, `blobhash` | The corresponding EVM environment facts are unavailable. |
| `return`/`stop` during contract creation | **Hard compile error**; see [below](#contract-creation-that-ends-with-return-or-stop). |
| `return`/`stop` that would end a public library call from outside the library function's own body | **Hard compile error**; see [below](#a-halt-that-would-end-a-public-library-call). |
| Assembly that touches memory inside a public library call | **Hard compile error**; see [below](#assembly-that-touches-memory-inside-a-public-library-call). |

## Contract creation that ends with `return` or `stop`

A hard compile error. On EVM the constructor is initcode and whatever it returns becomes the deployed code: `return(p,
s)` deploys memory `[p, p+s)` instead of the compiled contract (data-contract and metamorphic constructors), and
`stop()` deploys empty code, so every later call finds no functions. An AVM application's program is fixed by its
create transaction and cannot come from the constructor. The check covers solc's creation call graph: constructors, constructor modifiers, state-variable
initializers and every internal function they call, directly or through a Yul function or function pointer. It is
conservative: a helper that also runs later, or whose halt the constructor never actually reaches, is refused too.
Self-calls and public library calls return from their own frame and are allowed.

## A halt that would end a public library call

A hard compile error. On EVM a public library function runs in its own frame (a DELEGATECALL), and a halt anywhere in
it ends that frame: the caller goes on. puya-sol runs the library function as a subroutine of its caller, which a halt
in the function's own assembly (or a Yul function there) ends. In place that halt is a `stop`: a `return` reads the
memory it returns, and assembly that touches memory is refused in a library call (next section). Refused: a halt in an
internal function or a modifier that the library call reaches, in a library function that has modifiers, and in a
public library function the program also runs by internal calls (in its caller's frame, where the halt ends whatever
that frame is; a call by name in a library function the program never runs does not count). `--link-library` runs the
library in its own application, whose call each of these halts ends. Only a function a DELEGATECALL enters (`L.f()`
from outside the library) has a frame of its own: a public library function the program reaches only through a call by
name inside the library runs in its caller's frame on EVM too, and its halts end the call as an internal function's
do.

## Assembly that touches memory inside a public library call

A hard compile error. On EVM a public library function runs in its own frame with empty memory: the free memory
pointer is 0x80 and the arguments are decoded from 0x80 on. puya-sol runs an unlinked library function in its caller's
memory and copies arguments and results at the call, so assembly there can find other bytes than in a frame of its
own: poseidon-solidity's `PoseidonT3.hash`, for example, reads its argument at 0x80, where the caller's memory holds
other data; a scratch word the block has not written holds what the caller left in it; the word after a `bytes` argument, and the
argument's padding, are the caller's. Which blocks are safe is not decided case by case. Refused: assembly in the
library function, in a function it calls or in a modifier that reads or writes memory (`mload`, `mstore`, `keccak256`,
the copy and call builtins, `log`, `msize`, and `return` and `revert`, which read what they return, even with no data)
or that names a memory variable, whose value is an address. A `memory-safe` mark changes nothing: it is solc's promise
about which memory a block touches, not about what the block finds there. What runs in place: assembly that touches no
memory (arithmetic on values, storage, `stop`), and Solidity code, whose memory arguments and results are copied at
the call. Only a function a DELEGATECALL enters (`L.f()` from outside the library), and what it reaches, has memory of
its own on EVM: an internal library function, and a public one the program reaches only through a call by name inside
the library, run in their caller's memory there too, and are not refused. The way out is to link the library, which
then runs in its own application with memory of its own; the error names the library and the options to pass
(`--delegatable --delegate-calls --link-library <name>`).
