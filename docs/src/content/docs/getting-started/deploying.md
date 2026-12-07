---
title: "Deploying contracts"
description: "The deployment steps for each way puya-sol builds a contract: one program, creation and runtime programs, child programs in boxes, and delegate copies."
---

How a compiled contract is deployed depends on how it was built. Every shape starts as the
[tutorial](first-contract.md) does: create the application, fund its account, run the constructor with
`__postInit`. The options below add steps. The test suite deploys every shape with the function `deploy` of
[`tests/solidity-semantic-tests/framework/deploy.py`](https://github.com/algorandfoundation/puya-sol/blob/main/tests/solidity-semantic-tests/framework/deploy.py),
which is the tested form of the steps on this page.

## One program (the default)

1. Create the application from `<C>.approval.bin` and `<C>.clear.bin`, as a NoOp call, with the state schema
   `<C>.arc56.json` lists and enough extra pages for the two programs (one page per 2 KiB beyond the first).
2. Fund the application's account: 100,000 microAlgos plus the minimum balance of the boxes the constructor and the
   first calls write ([costs and limits](../reference/costs-and-limits.md)).
3. If the ARC-56 lists `__postInit`, call it with the constructor's arguments, from the creator. Until then every
   other call is rejected; it runs once.

A constructor that takes value (`constructor() payable`) reads `msg.value` from a payment to the application placed
immediately before the `__postInit` call in its group.

Under `--contract-abi evm` the ARC-56 lists no methods: `artifact-manifest.json` gives the lifecycle routes
(`__postInit(...)`, `__provisionChildProg(...)`) with their selector and the `OnCompletion` each call needs, and each
call carries the 4-byte selector in its first application argument and the EVM ABI body in the second. Who can be
`msg.sender` in that profile is described in [address identity](../evm/address-identity-evm.md).

## Creation and runtime programs (`--creation-runtime-separation`)

1. Create the application from `<C>.approval.bin` (the creation program), with the larger of the two schemas
   `<C>.arc56.json` and `<C>__runtime.arc56.json` declare and the extra pages the larger of the two programs needs.
2. Fund it.
3. Call `__postInit(...)` as an `UpdateApplication` call that carries `<C>__runtime.approval.bin` and
   `<C>__runtime.clear.bin`. The constructor runs, and the application runs the runtime program from the next call
   on. Clients then use `<C>__runtime.arc56.json`. Nothing checks the program this call carries: if it carries
   `<C>.approval.bin` (what a client built from `<C>.arc56.json` sends), the application can never be used, updated
   or deleted afterwards.

See [`--creation-runtime-separation`](../reference/options.md#--creation-runtime-separation).

## Child programs in boxes (`--child-programs-via-box`)

A contract that creates others with `new` reads their programs from its own boxes `__cp_<Child>`. A contract that
is itself created with `new` embeds the programs of the contracts it creates, since only its creator could fill its
boxes: the manifest lists the children that are read from boxes.

1. Create the application from `<C>.approval.bin` and fund it.
2. For each child the manifest lists under `childPrograms`, fund the application's account with the box's minimum
   balance, 2,500 + 400 per byte of the box name and the child's `<Child>.approval.bin`, then call
   `__provisionChildProg(name, total, offset, chunk)` from the creator, once per chunk: `name` is the box name,
   `total` the program's length, `offset` where `chunk` goes.
3. Call `__postInit(...)`; the boxes must be complete before the first `new` runs.
4. To fix the children's code for good, rekey the creator account to the application: nobody can call
   `__provisionChildProg` again. Until then the creator can replace a child's program, and every contract created
   afterwards runs the new one.

See [`--child-programs-via-box`](../reference/options.md#--child-programs-via-box).

## Delegate copies (`--delegatable`, `--delegate-calls`, `--self-calls`)

A delegatecall runs in a transient copy of the target's runtime program. A target (every contract under
`--delegatable`) publishes that program, `<C>__runtime.approval.bin`; a caller (every contract under
`--delegate-calls`) creates the copies, applications made in the name of its creator, so its creator account is handed
to it. A contract that calls itself under `--self-calls` (the compile log names it) is both. Each is created by a
creator that is then rekeyed to it: a target's rekey fixes its published program, a caller's lets it make copies.

1. **Take a fresh creator.** A contract that creates copies itself (it delegatecalls, calls a linked library or calls
   itself) opens its boxes to every application of its creator, so the creator must be an account that has created
   no application before: the create call fails otherwise (`a delegatable app needs a fresh creator`). A contract
   that is only a delegatecall target keeps its boxes closed and takes any creator. Fund the creator for the
   application's creation and for the copies it will create; the application's account tops it up during a call when
   it falls short.
2. **Create the application** from `<C>.approval.bin` and `<C>.clear.bin`, sent by the fresh creator, with the
   schema of `<C>.arc56.json` and the extra pages the programs need. The constructor runs for a designated deployer:
   the first account of the create transaction's account references, or the creator when there is none. Name your
   usual account there, since the creator cannot send transactions after step 5.
3. **Fund the application's account**, including, for a target, the minimum balance of the program box of step 4:
   2,500 + 400 x (15 + the length of `<C>__runtime.approval.bin`): the 14 bytes of the box's name and the one byte
   the box holds before the program.
4. **Publish the runtime program** (a target). From the creator, call `__provisionChildProg("__cp_$delegate", total, offset,
   chunk)` once per chunk of `<C>__runtime.approval.bin` (the test harness sends 1,900-byte chunks). Each box
   reference of a transaction covers 2 KiB of a box, and a transaction carries at most 8: for a larger program, other
   transactions of the same group carry the rest of the references.
5. **Rekey the creator to the application**: a payment of 0 from the creator to itself with `rekey_to` set to the
   application's address. From then on only the application can use the creator: nobody can publish another program,
   and a caller creates and deletes copies with it. The payment can be the first transaction of the `__postInit`
   group. A caller cannot work without this step. A target that makes no copies can: no call checks its creator, and
   until the rekey the holder of the creator's key can replace the published program.
6. **Run the constructor**: call `__postInit(...)` from the designated deployer, if the ARC-56 lists it. Only that
   account can.

**What a verifier checks.** A `delegatecall` runs whatever a target's `__cp_$delegate` box holds, and checks neither
its contents nor who can change them. Two facts on chain settle both, once:

- the box holds one byte (the authorities and the slot hash) followed by exactly the bytes of the program the build
  wrote, `<C>__runtime.approval.bin`;
- the creator account's auth address is the application's address. Only the application can then use the creator,
  and it never publishes. For a target that creates no copies, the box cannot change again. A contract that also
  creates copies opens its boxes to its family, so code it delegates to can write the box, as it can write any of
  the contract's storage: trust in that code covers it.

For a contract that creates copies, check one thing more. The create call checks that the creator is fresh, but
nothing stops the creator from creating another application between the create call and the rekey of step 5; that
application would stay in the family for good and could write the contract's storage boxes. So check that every
application the creator account created is this one or one of its copies (an indexer lists them; copies are deleted
after their call, except those `--reuse-delegate-copies` keeps).

Each later call that runs a copy makes more inner transactions than an ordinary call (n self-calls in one
transaction cost n + 2) and needs box references for the storage it touches plus the program box; its fee covers
the inner transactions ([costs and limits](../reference/costs-and-limits.md)). See
[`--delegatable`](../reference/options.md#--delegatable), [`--delegate-calls`](../reference/options.md#--delegate-calls)
and [`--self-calls`](../reference/options.md#--self-calls).
