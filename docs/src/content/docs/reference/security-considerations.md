---
title: "Security considerations"
description: "What a compiled application accepts, who can do what to it, and what a deployer or an auditor verifies."
---

This page is for whoever deploys a compiled contract or reviews one: what the generated application accepts, which
accounts hold which powers, what to check on chain, and which differences from the EVM change a security assumption.
How to report a vulnerability in the compiler is on the [security page](../contributing/security.md).

## Status

puya-sol has not been audited. Treat the compiler as part of what you review:

- Record the compiler you built: `puya-sol --version` prints its version, its solc and its commit, and
  `build/puya-sol-build-manifest.txt` adds the submodule revisions, the toolchain and Boost versions, and the hashes
  of the compiler and of the bundled library. Record the command line too: options change the program.
- `artifact-manifest.json` in the output folder names the compiler and lists each file written, with its length and
  hash.
- To verify a deployed application, build the same source with the same compiler and options and compare
  `<C>.approval.bin` with the application's approval program on chain.

## What an application accepts

- **Only `NoOp` calls.** `UpdateApplication`, `DeleteApplication`, `OptIn` and `CloseOut` are refused for everyone,
  the creator included. The one exception is a contract built with
  [`--creation-runtime-separation`](options.md#--creation-runtime-separation): its creation program accepts a single
  update, from the creator, in the call that runs the constructor and installs the runtime program.
- **It is permanent.** Nobody can update or delete it, so the application and its minimum balance stay.
  `selfdestruct` does not delete it either: it pays out what is above the minimum balance and ends the call
  ([Addresses under the EVM profile](../evm/address-identity-evm.md)). Upgrades go through proxies, as on the EVM.
- **It has no administrator of its own.** The compiler adds no owner, pause or rescue function: whatever control
  exists is what the Solidity source declares.

## Construction

The create transaction installs the program; the constructor runs in a second call, `__postInit`
([deploying](../getting-started/deploying.md)).

- Until `__postInit` has run, every other call is rejected.
- Only the creator can call it, and only once. A constructor that reverts leaves the application waiting for the
  creator's next attempt; nobody else can finish or block it. For a contract that takes part in delegatecalls the
  caller is the deployer named in the create transaction instead.
- A contract that loads the programs of its children from boxes (`--child-programs-via-box`) or publishes its own
  for delegatecalls has one more route, `__provisionChildProg`, which only the creator can call. It stays callable
  until the creator account is rekeyed to the application: see what a verifier checks below.

## Delegatecalls

A `delegatecall` runs the target's published program as a temporary application that works on the caller's
storage. As its code requires, it also holds the caller's escrow account (to pay) and creator account (to delegate
further) for the call, and it must hand back what it took or the call fails. This is as total as on the EVM:

- **Never delegatecall an address a caller supplies.** The code at that address gets the contract's storage and
  funds.
- The call checks that the target was built with the same `--storage-hash`. It does not check which program the
  target publishes or who can still replace it. [What a verifier checks](../getting-started/deploying.md) lists the
  facts that settle both: the published box against the build's runtime program, the creator account's rekey, and
  for a contract that creates copies, the applications its creator made.

## Value and identity

- **`msg.value` is the payment right before the call** in the same group, in microAlgos. One payment cannot count
  for two calls. The payer is not compared with the caller: a payment from any account, placed before the call,
  is the call's value.
- Anyone can pay the application's account without calling it; `receive()` does not run for such a payment.
- `msg.sender` is the calling account, or the calling application. What an `address` holds depends on the profile:
  [application addresses](../evm/application-addresses.md), and under the EVM profile
  [address identity](../evm/address-identity-evm.md), which also describes the account that lets an Ethereum key
  act as `msg.sender` and what its signature covers.

## Who pays

- **Storage.** Each box holds a minimum balance, taken from the application's account when the box is created and
  given back when it is deleted ([costs the escrow pays](../evm/costs-the-escrow-pays.md)). A call that writes new
  storage fails when the account cannot cover it: keep the account funded.
- **Contracts created with `new`** are funded from the creating contract's account; the compiler prints the amount at
  every `new`.
- **Delegate copies** hold a minimum balance while they exist, paid by the creator account and topped up from the
  application's account.
- **Fees.** Inner transactions carry a fee of zero: the caller's transaction pays for them. The exception is
  [`--ensure-budget`](options.md#--ensure-budget-fn) on `__postInit`, whose extra calls are paid from the
  application's account.

## Differences that change a security assumption

Each is described in full under [EVM divergences](../evm/index.md).

- **`view` and `staticcall` are not read-only.** The AVM does not stop a callee from writing
  ([what the compiler enforces](../evm/compiler-enforcement.md)).
- **A failed call aborts the whole transaction.** A `catch` clause never runs, and a low-level call never returns
  `false` ([other differences](../evm/other-entries.md)).
- **A contract cannot be re-entered.** The AVM rejects a call into an application that is already running, so code
  that relies on a callback into the caller fails instead.
- **Transient storage lasts one application call**, not one transaction
  ([transient storage scope](../evm/transient-storage-scope.md)).
- **`block.prevrandao` is not secure randomness**: it is a seed known in advance
  ([block seed and calldata](../evm/seed-and-calldata.md)).
- **`block.timestamp` is the previous block's time, and `block.number` counts Algorand rounds**, which are much
  shorter than Ethereum blocks ([other differences](../evm/other-entries.md)). A delay or a deadline written in block
  numbers means a different span of time.
- **An unused `uint64` operation can lose its overflow check** ([known limitations](known-limitations.md)).

## Experimental options

[`--reentrant-calls`](options.md#--reentrant-calls) is an unfinished prototype and prints a warning on every run. Do
not deploy a contract built with it.
