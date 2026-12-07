---
title: "Constructors, calls and other differences"
description: "Deferred constructors, calls between contracts (try/catch, re-entrancy, self-calls, low-level calls, delegatecall), addresses and code, and smaller differences from solc."
---

## In short

- Catch clauses are unreachable (a failing inner transaction aborts the transaction) and need `--allow-divergence try-catch`; low-level calls to applications need `--allow-divergence low-level-call-outcome`.
- Constructors run in a separate creator-only `__postInit` call after the create transaction; other calls are rejected until then.
- Reentrancy (A to B to A) aborts. Calls through an interface value holding `this` abort; call `this.f()` directly.
- A contract that calls itself (`this.f()`) compiles only with `--self-calls` (or `--delegatable` with `--delegate-calls`). The call then runs as a real call through a transient copy of the program; events it emits are logged by the copy.
- A checked `uint64` `+`, `-`, `*` or `**` whose result is never used loses its overflow check: as an expression statement at `--optimization-level 2` (the default), as an unused local at every level.

## Constructors and deployment

- Deferred constructors: a constructor that needs the created application
  (boxes, `msg.sender`, `new`, AVM library calls, inline assembly; in
  practice every constructor and non-constant state initializer, since storage
  lives in boxes) runs in a separate creator-only
  `__postInit` call after the create transaction. Until then the application
  accepts only its creator's `__postInit` and child-program provisioning
  calls; every other call, bare calls included, is rejected. Under `--delegatable` or `--delegate-calls`, and for a contract that
  calls itself, `__postInit` is accepted only from the deployer the create transaction names in `Accounts[1]`
  (by default the creator); that account is the constructor's `msg.sender`. As on EVM, no
  call ends construction without running the constructor. In the ARC-4
  profile these lifecycle methods are ARC-4 methods (listed in the ARC-56,
  called like any method). Under `--creation-runtime-separation` `__postInit` is an UpdateApplication call that
  installs the runtime program `<C>__runtime`; contracts created with `new` keep one program. In the EVM profile (`--contract-abi evm`) they are EVM routes like every other
  route: `ApplicationArgs[0]` is the keccak selector of
  `__postInit(<constructor parameter types>)` or
  `__provisionChildProg(bytes,uint64,uint64,bytes)`, `ApplicationArgs[1]`
  the EVM-encoded body; the compiler writes their signatures, selectors and
  the completion each call needs to `artifact-manifest.json` under
  `lifecycle` (per contract), since they are not ARC-56 methods there. A parent's `new C(...)` and child-program
  provisioning use the same encoding. `__postInit` takes a payment in its
  group whatever the constructor's payability (deploy tooling funds box
  minimum balances that way), where the EVM rejects value sent to a
  non-payable constructor; a parent's `new C()` sends one only when it passes a
  value (`new C{value: v}()`) or when the constructor calls code that reads `msg.data` or `msg.sig`.

- Delegate copies (`--delegatable`, `--delegate-calls`): the deployment is a group (create the
  application, publish its program into the `__cp_$delegate` box, rekey the
  creator to the application); a copy is a fresh application created for the
  call and deleted after it. Its creator account (the family creator) holds the
  copy's minimum balance while it exists; the escrow tops that account up when
  it is short. Events the delegated code emits are logged by the copy's
  inner call, not by the caller's transaction. Each call needs box
  references for the storage it touches plus the program box, inner calls
  nest at most 8 deep (AVM), and a child created with `new` can delegate only when it gets its own creator: a
  child whose code delegates or calls itself does, and so does every child under `--delegatable-children`.

- `selfdestruct(payable(address(this)))` on an escrow whose minimum balance holds nothing (no boxes or created
  applications), whatever its balance, aborts ("cannot close account to its sender"), where EVM succeeds; inside a
  delegate copy, `selfdestruct` closes the storage escrow it was handed.

## Calls between contracts

- try/catch catch-clauses: unreachable — a failing inner txn aborts the whole
  transaction. Compilation requires `--allow-divergence try-catch` (success
  paths are equivalence-tested).

- Reentrancy in general: the AVM rejects any inner call into an app that
  is already executing (A→B→A aborts), where the EVM allows it. Contracts
  RELYING on reentrancy cannot be expressed; reentrancy-guarded code is
  unaffected.

- Low-level calls (`t.call`/`staticcall`, and Yul `call`/`staticcall`) to
  application targets submit a real inner app call and require `--allow-divergence
  low-level-call-outcome`; `staticcall` additionally warns about the missing
  read-only guarantee. A rejected inner call aborts the whole transaction
  (`ok == false` is not catchable). As on EVM, a call to an address without
  code (an ordinary account, or an encoded application ID with no application)
  succeeds with empty return data whatever the data: the optional value is
  paid to that account (a nonexistent application's derived account,
  `sha512_256("appID" ++ id)`), and a no-value call sends no inner
  transaction. Empty data executes an existing application's
  `receive()`/`fallback()`, including explicit zero value and runtime-empty
  payloads. Empty calldata is a bare application call (no `ApplicationArgs`):
  a hand-built call carrying one empty argument reaches `fallback()`, not
  `receive()`. Every successful path replaces the return-data buffer, including
  clearing it for an account without code. The value-transfer permissions
  above still apply.

- ARC-4 contracts route only native ARC-4 calls by default. A low-level call
  whose data names its declaration (`abi.encodeWithSelector(I.f.selector, ...)`,
  `abi.encodeCall(I.f, (...))`) is sent as that method's native ARC-4 call, and
  its ARC-4 return record comes back re-encoded as EVM ABI return data (an empty
  record stays empty), so SafeERC20-style `abi.decode(data, (bool))` works.
  The call's arguments are the encoder's operands (also for self-calls named
  by `abi.encodeWithSignature`), so an address argument is the whole account.
  If the parameter's decoder would change an operand (a narrowing, a sign
  change, a different arity), every argument is instead decoded from the
  encoding, where an address has 160 bits. A returned address is an ABI word
  in the return data holding the whole account: `abi.decode` reads all 32 bytes
  (see [address words](address-words-arc4.md)).
  Other EVM calldata (`abi.encodeWithSignature(...)`, raw bytes, or any of these
  encoders reaching the call through a helper or a local, as OZ
  `Address.functionCall` does) reaches an ARC-4 contract only if it was compiled
  with `--evm-calldata-routes`, which adds an EVM-ABI route for every method
  (about 50-100 bytes each); without it the call matches no method: it runs the
  contract's `fallback()` if there is one, and is otherwise rejected, which aborts the transaction. `--contract-abi evm` contracts always take EVM calldata. An ARC-4
  `.selector` taken from a variable, `msg.sig`, a function pointer or Yul keeps
  its ARC-4 head, so the method's native route runs on the EVM ABI body. That
  works only for a method with one argument whose ARC-4 encoding is as long as
  its ABI encoding (a `uint256`, an `address`, whose ABI word is the whole
  account, or a struct of `uint256` fields): with a `uint8`, a dynamic argument such as
  `bytes`, or a second argument, the route's argument check fails, and the
  failure aborts the transaction instead of returning `false` to the caller. A selector held in a
  `bytes4` local and passed to `abi.encodeWithSelector` embeds the ARC-4
  selector (`abi.encodeCall` and a direct `I.f.selector` operand match solc).
  Translating every materialised ARC-4 head would cost every such program;
  use `abi.encodeCall` or `--contract-abi evm`.

- Self-calls (`this.f()`, `this.x()`, `address(this).call/staticcall`,
  `payable(address(this)).transfer/send`, external function pointers to this
  contract): the AVM forbids an app
  calling itself. Without `--self-calls` (or `--delegatable` with `--delegate-calls`) such a call is a compile error. With it, the
  contract that calls itself is built with the
  `--delegatable` machinery and each self-call is a real CALL through a
  transient copy of its own program (fresh memory, `msg.sender ==
  address(this)`, `msg.value` = the value sent, which moves nothing; as on
  EVM a value above `address(this).balance` still fails the call: a typed call
  reverts, a low-level call returns `(false, "")`, `send` false and `transfer`
  reverts).
  `transfer`/`send` to self run `receive()` (else `fallback()`) without the
  2,300-gas stipend: a receiver that writes storage succeeds where the EVM
  runs out of gas. The `{gas: g}` call option is evaluated and ignored for the same reason (a
  warning, no `--allow-divergence` token): a call the EVM stops at `g` gas completes. Such a
  contract needs a fresh creator and publishes its runtime-only program at
  deployment (as `--delegatable`: create, publish, rekey the creator to the
  application, then run the constructor, so a constructor can delegatecall). The
  published program answers every method, not only the self-called ones. One copy serves every self-call of a
  transaction: n self-calls cost n + 2 inner transactions (more only when the
  callee needs the storage escrow or delegates further), and the family creator
  account holds the copy's minimum balance while it exists (topped up from the
  escrow when short). Events emitted in a self-call
  are logged by the copy (its inner transaction), not by this app. A
  reverting self-call still aborts the whole transaction (low-level
  self-calls and `send` need `--allow-divergence low-level-call-outcome`, as any
  low-level call); `staticcall` to self does not enforce staticness;
  the copy shares the caller's `transient` words. `tx.gasprice` and
  `block.gaslimit` read in the copy are the inner call's: its own `Fee` (0, the
  outer transaction pays the inner fees) and `GroupSize x 700` of its inner
  group (700), so `this.gp() == tx.gasprice` and `this.gl() == block.gaslimit`
  are false where the EVM gives true (`--evm-block-gas-limit` makes
  `block.gaslimit` one constant everywhere). A delegate copy (of a `--delegatable` target)
  reads them the same way. During construction a
  self-call finds no code, as on EVM: low-level ones succeed with no data,
  typed ones revert. Yul `call` to `address()` is an inner call to
  self, which the AVM rejects. In the ARC-4 profile, self-call data the
  source does not name (built at runtime) reaches the copy as EVM calldata:
  the program its copies run carries the EVM calldata routes.

- A call through an interface value that holds `this` (`I i = this; i.f()`, a
  stored, returned or passed `this`, `using L for I` on `this`) aborts with
  "attempt to self-call": only calls the compiler can see are self-calls
  (`this.f()`, `address(this).call`) run through a copy. Call `this.f()`
  directly. Emulating every interface receiver would cost every typed call
  site a run-time check.

- `delegatecall`: rejected by default because there is no AVM analogue (Yul
  `delegatecall` included: it names `--delegate-calls` in its diagnostic).
  `--allow-divergence delegatecall` makes it compile into a call that fails
  when it is reached, rather than running foreign code. Yul `create2`,
  `selfdestruct`, and metamorphic patterns remain hard errors. A
  `delegatecall` in code that no public or external function reaches is not
  an error. Under `--delegate-calls` delegatecall runs, but
  a failing delegated copy aborts the transaction instead of returning
  `false`, so it also needs `--allow-divergence low-level-call-outcome`
  like any low-level call. A delegate copy runs only for a caller built with its own slot hash (`--storage-hash`:
  keccak or sha256; [storage format](../internals/storage-format.md)): implementations behind one proxy
  must be compiled with the same one, and a mismatch reverts ("delegatecall
  target was built with a different --storage-hash"), where EVM reads the same words.

## Addresses, balances and code

- Payments, balance queries and ASA operations to an address whose first 24
  bytes are zero resolve it to application id `uint64(addr)`: such an address
  is never an ordinary account here. The AVM refuses to look up an application
  id of 255 or less, so a call, value transfer or balance query that reaches
  one (a precompile address held in a variable, for example) fails the
  transaction; a precompile runs only when its address is a compile-time
  constant (see [Bounded buffers, precompiles and call
  results](buffers-precompiles-calls.md)).

- `address.balance` is denominated in microAlgos, not wei, and requires
  `--allow-divergence address-balance-units`. `msg.value`/`callvalue()` are
  microAlgos too and only warn. A contract's own balance
  (`address(this).balance`, Yul `selfbalance()`, or any address equal to its
  own, e.g. a stored `address(this)` or Yul `balance(address())`) is what it can spend: its
  escrow's balance above the minimum balance the AVM locks (boxes, created
  applications and copies), so a fresh contract reads 0 as on the EVM and
  sending its whole balance works. Storage the contract creates raises that
  minimum, so its balance drops by the box deposit (see [Costs the escrow
  pays](costs-the-escrow-pays.md)); it reads 0, not a negative amount, while a
  new box's deposit is not yet covered. Other accounts' `.balance` is their
  whole balance.

- `.code`, `.code.length` and Yul `extcodesize` compile with a warning: an
  application's code is not EVM bytecode. `.code` is the application's
  approval program; `.code.length` is the program's allocated size (whole
  pages), not its exact length, for `address(this)` too. They answer for
  `address(this)` and for application addresses (`bzero24 ++ itob(appId)`);
  any other address, and an application id with no application, has no code.
  Another application must be available to the transaction (in its reference
  arrays). `.code` of a program over 4,096 bytes fails, since one AVM value
  holds at most that; `.code.length` does not. During construction
  `address(this)` has no code and other applications keep theirs. The address
  expression is evaluated in every case.

- `.codehash` supports direct self (approval-program hash, empty-code hash
  during construction) and the existing constant zero/precompile convention
  (zero for address 0, empty-code hash for the precompile addresses 0x01–0x11 and 0x100). These constants
  are not account-existence facts. Other receivers, including arbitrary
  nonzero literals, are compile errors. Yul `extcodehash` remains unsupported.

## Smaller differences

- `block.number` is the Algorand round and `block.timestamp` is the timestamp of the previous block (`global Round`,
  `global LatestTimestamp`). Both compile without a warning and without an `--allow-divergence` name. A round lasts a
  few seconds where an Ethereum block lasts twelve, so a delay, a vesting schedule or a deadline counted in block
  numbers covers a different span of time; and within one block every call reads the same timestamp, one block
  behind.

- A checked `uint64` `+`, `-`, `*` or `**` whose result is never used loses its
  overflow check: as an expression statement (`a + b;`, `a ** b;`) at `--optimization-level 2`, and as an unused local
  (`uint64 u = a + b;`) at every level:
  the compiler relies on the AVM's own overflow trap, and Puya's optimizer
  removes an AVM operation whose result is unused, trap included. solc reverts
  with `Panic(0x11)`; the AVM call succeeds. A used result keeps its check, and
  narrower and 256-bit types are unaffected (their range check consumes the
  value). `--optimization-level 0` keeps an expression statement's operation.

- Proxy contracts and EIP-1967 slots compile as ordinary Solidity: no contract or slot is treated specially.

- `msg.sig` and `msg.data` inside an unlinked public library function reached
  by an external call (`L.f(x)` from a contract) are the outer call's. In the EVM profile, unless the function
  has a calldata frame (a calldata parameter, or calldata read in assembly), such a call rebuilds the library's
  calldata, selector included, as the DELEGATECALL would; in the ARC-4 profile only assembly reads
  (`calldataload`, `calldatasize`) see the rebuilt calldata, and `msg.data` and `msg.sig` stay the outer call's. Unlinked libraries are inlined; `--link-library`
  matches EVM in every case. Calls between library functions match EVM. The
  return data after an unlinked call is the ABI encoding of its results, and
  the library starts with none, as after a DELEGATECALL (kept only in programs
  whose assembly reads return data).

- Stored internal function pointers are numbered in first-reference order and
  the number is what storage holds: an upgrade that changes the order of
  first references renumbers them, so an upgradeable contract must keep its
  internal function references in a stable order or re-initialise stored
  pointers.

- Storage keeps solc's slot numbers in boxes ([storage format](../internals/storage-format.md)):
  one page box per 64 slots, named by the page's first slot.
  ARC-56 does not describe the boxes.

- Indexed reference-type event parameters (arrays, structs, strings, bytes):
  under `--events evm` they are logged as solc's topic (the keccak of the
  value's in-place encoding, nested dynamic data included), and the
  default ARC-28 events ignore `indexed`; see [wire conventions](wire-conventions.md).
  ARC-4 selectors hash the whole method signature, return type included; see
  [selectors and interface IDs](arc4-selectors.md).

- Dirty narrow values: a narrow value inline assembly wrote with bits outside
  its type (`v := 0x1ff` for `uint8 v`, `b := 2` for `bool b`,
  `f := 0x10000000000000005` for an internal function pointer) keeps its whole
  word wherever solc moves it without cleaning it, in both codegens: a copy, a
  conversion to its own type (`uint8(v)`), a conditional (also between tuples; via-IR cleans a branch whose
  tuple type is not the conditional's, `(v, 2)` in `c ? (v, 2) : (3, 4)`), an assignment, an
  internal call's argument and result (direct, virtual, `super`, library, bound
  under via-IR, through a pointer, a user-defined operator), a modifier's or a
  base constructor's argument, a returned tuple. Assembly that reads it there reads `0x1ff`, as on
  the EVM; a Solidity use cleans it, as solc's does, and so does a conversion to
  another type (`uint16(v)`), as via-IR codegen's does. Solidity leaves these
  bits unspecified. What differs:
  - an operation on the word gives the result of the cleaned value: `&`, `|`,
    `^`, `&&` and `||` in both codegens (`v ^ 0` reads back as `0xff`, solc's as
    `0x1ff`), and under `--codegen legacy` also `unchecked` arithmetic, `~`, `<<`,
    a narrowing conversion (`uint8(w)` of a `uint16 w`, `bytes2(x)` of a
    `bytes4 x`), `wrap` and `unwrap` of a user-defined value type, whose bits outside the type legacy codegen
    leaves (`v += 1` reads back as 512, `bytes2(bytes4(0xffffffff))` as
    `0xffffffff`) and puya-sol clears, as via-IR codegen (the default) does (0,
    `0xffff`);
  - the result of a function with modifiers is cleaned when it returns, where
    solc returns the word;
  - an internal function pointer whose word is past 64 bits names no function
    (a call through it panics with 0x51, as via-IR codegen's does), and two such
    pointers compare equal in Solidity, where solc compares the words; written
    to storage or to a memory struct, such a pointer reads back as 2^64 - 1,
    where solc reads back its low 64 bits from storage and, from memory, the
    low 64 bits under legacy codegen and the whole word under via-IR;
  - an external function pointer's `.selector` assigned in assembly keeps only
    its low 4 bytes, where solc keeps the whole word for assembly reads
    (Solidity reads match).

- A narrow storage-array index with dirty bits from assembly (`uint8 i := 0x101`)
  is cleaned before the bounds check in both codegens, so `s[i]` reads index 1.
  This matches legacy codegen; solc's via-IR codegen uses the raw word and
  panics (0x32).

- An enum in storage that holds a value outside its type's range (written by
  assembly, or left by an upgrade that removed members) fails at
  every read, in both codegens (with no revert data, as the
  [panic codes](wire-conventions.md#panic-codes) say; solc's code is 0x21).
  solc checks it only where the value is used:
  converted, compared, returned, ABI-encoded, copied into a memory struct or
  array, or served by a getter. A read whose value is only kept in a local,
  copied to another local or passed to an internal function that ignores it
  returns on solc and reverts here. Reading or writing a neighbouring member
  of the same storage word works and keeps the enum's byte, as on solc.
