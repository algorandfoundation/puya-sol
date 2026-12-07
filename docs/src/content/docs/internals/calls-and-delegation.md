---
title: "Calls and delegate copies"
description: "How external calls, value transfers and emulated delegatecalls become AVM transactions."
---

Every contract is one Algorand application. Calls between contracts are inner transactions; `delegatecall` has no AVM
counterpart and is emulated under `--delegate-calls` (in the caller) and `--delegatable` (in the target) by running a
temporary copy of the target's program. The code is in
`src/builder/calls/`; the identity of the running code (`this`, `msg.sender`, `msg.value`) is in
`src/builder/avm/ExecutionContext.cpp`.

## External calls

```mermaid
sequenceDiagram
    participant A as App A (caller)
    participant B as App B (callee)
    A->>B: inner application call<br/>(ARC-4 method or [selector, EVM ABI body])
    Note over A,B: a payment from A's escrow in the same<br/>inner group carries msg.value
    B-->>A: return log (ARC-4 or EVM ABI data)
    Note over A: a failed inner call aborts the whole<br/>transaction: catch clauses never run
```

`msg.sender` in B is A's Solidity address, `bzero24 ++ itob(appId)`, and `address(B)` resolves to B's escrow
wherever an account is needed (payments, balances). See [application addresses](../evm/application-addresses.md).

## Delegate calls (`--delegate-calls`, `--delegatable`)

At deployment the deployer writes the contract's runtime-only program `<C>__runtime` into the application's
`__cp_$delegate` box through `__provisionChildProg` and rekeys the creator account to the application, after which
nobody can publish another program. A `delegatecall` to such a target runs the target's code against the caller's
storage, escrow and message context:

```mermaid
sequenceDiagram
    participant S as Storage app (caller)
    participant C as Family creator
    participant D as Copy D
    participant T as Target app
    S->>T: read the __cp_$delegate box
    Note right of S: same slot hash?
    S->>C: top up D's minimum balance if short
    C->>D: create D from T's program
    S->>D: call with the context envelope + authorities
    Note right of D: run T's code on S's boxes
    D-->>S: return record, authorities back
    S->>D: delete D
```

1. The caller reads T's `__cp_$delegate` box: one byte holding the authorities a copy may need (bits 0..1) and the
   hash T derives hashed slots with (bit 2), then T's runtime-only program (under `--delegate-routes`, the program
   box that `"__cp_r" ++ selector` names, if T has one).
2. It checks that T was built with its own slot hash (`--storage-hash`), since the copy works on the caller's
   storage. It does not check who holds T's creator account: whether T's published program can still change is
   settled by the deployer's rekey, which verifiers check ([deploying](../getting-started/deploying.md)).
3. It tops up the family creator account if that account cannot hold the copy's minimum balance.
4. The family creator creates copy D from T's program, so D shares the caller's creator and can reach its boxes.
5. The caller calls D with the context envelope in the Note (storage app, code app, `msg.sender`, `msg.value`, the calling application; for a
   DELEGATECALL also the caller's transient-storage tag) and
   hands over the authorities D needs. D verifies the envelope and runs T's code against the caller's boxes.
6. D returns its record and rekeys the authorities back; the caller checks they came back and deletes D, unless
   `--reuse-delegate-copies` keeps it for later calls.

The copy is created by the family creator account, which holds its minimum balance while it exists; the storage escrow
sends only a shortfall. Self-calls (`this.f()`, under `--self-calls`) and linked libraries (`--link-library`) use the
same copy mechanism. See [constructors, calls and other differences](../evm/other-entries.md) for the limits (copy events, nesting depth,
box references).

## Contract lifecycle

```mermaid
sequenceDiagram
    participant D as Deployer
    participant A as Application
    D->>A: create (NoOp, no constructor yet)
    D->>A: fund the escrow (box minimum balances)
    D->>A: __postInit(constructor arguments)
    Note over A: runs initializers and the constructor.<br/>Until then only the lifecycle routes are accepted
    D->>A: routed calls (ARC-4 methods or EVM selectors)
```

A contract with a constructor (its own or a base's) or a non-constant state initializer defers its construction to
`__postInit`, sent by the creator (under `--delegatable` or `--delegate-calls`, by the deployer the create call names in `Accounts[1]`).
Until it runs, only the lifecycle routes (`__postInit`, `__provisionChildProg`) are accepted. Under
`--creation-runtime-separation`, `__postInit` is an `UpdateApplication` call carrying `<C>__runtime`; see
[your first contract](../getting-started/first-contract.md).
