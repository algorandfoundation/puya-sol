---
title: "Costs and limits"
description: "What deploying and calling a compiled contract costs on Algorand, and the protocol limits a contract runs into."
---

This page gathers, for someone deploying or calling a compiled contract, the costs and limits that the Algorand
protocol sets and that the EVM does not have in the same form. The numbers are those of the current consensus
version (v42) and AVM version 13, which the compiler targets.

## Deploying

- **Program size.** An application's approval and clear programs together hold at most 16 KiB: 2 KiB plus up to
  seven extra 2 KiB pages, requested when the application is created. Program bytes above 8 KiB are charged an extra
  fee at creation. A larger program compiles with a warning and cannot be deployed; see
  [program size](../getting-started/compiling.md#program-size).
- **The creator's minimum balance.** Creating an application raises the creator's minimum balance by 100,000
  microAlgos, plus 100,000 for each extra page and 28,500 for each global integer of the schema (25,000 plus 3,500).
  A compiled contract keeps its storage in boxes, so its schema is small (`Counter` of the
  [tutorial](../getting-started/first-contract.md) has one global integer).
- **The application's minimum balance.** The application's own account needs 100,000 microAlgos before it can hold
  anything, plus, for each box, 2,500 + 400 per byte of the box's name and content. Storage words live in boxes of
  up to 64 words each ([storage format](../internals/storage-format.md)), and the application's account pays for
  every box a call creates or grows, whoever sends the call
  ([costs the escrow pays](../evm/costs-the-escrow-pays.md)). Fund it before the constructor (`__postInit`) runs.
- **Permanence.** A compiled application answers NoOp calls only (and, under `--creation-runtime-separation`, the one
  `UpdateApplication` call of `__postInit` that installs its runtime program): it cannot be updated or deleted, and
  nobody can opt into it or close out of it, so its minimum balance stays locked. `selfdestruct` does not delete it. A contract that
  must change later is written as a proxy ([deploying delegate copies](../getting-started/deploying.md#delegate-copies---delegatable---delegate-calls---self-calls)).

## Calling

- **Fees.** Every transaction pays at least the minimum fee, 1,000 microAlgos. The inner transactions a call makes
  are sent with a fee of 0, so the call's own fee must cover one minimum fee for each of them (fee pooling), or the
  whole call fails. A call makes inner transactions for: calls to other contracts and `new`; value sent with
  `transfer`, `send` or `call{value: v}`; the `Asset` functions of the [AVM library](avm-library.md); delegate copies
  (`--delegate-calls`, `--self-calls`); and `--ensure-budget`. `algokit-utils` can work out the amount when the call is
  sent with `cover_app_call_inner_transaction_fees` and a `max_fee`.
- **Opcode budget.** An application call may spend 700 opcodes. The budget is pooled over the group: each application
  call in it, top-level or inner, adds 700, so a group of 16 calls that also makes 256 inner application calls has
  190,400 at most. A call that needs more fails with `dynamic cost budget exceeded`. Add application calls to the
  group, or compile with [`--ensure-budget`](options.md#--ensure-budget-fn), which makes inner calls that add budget
  from inside the program. Some operations cost far more than one opcode:

  | Operation | AVM cost (opcodes) |
  |---|---|
  | `keccak256` (also every mapping and dynamic-array slot under the default `--storage-hash keccak`) | 130 |
  | `sha256` (and slots under `--storage-hash sha256`) | 35 |
  | `ecrecover` (`ecdsa_pk_recover` and `keccak256`) | 2,130 |
  | BN254 point addition (`0x06`), scalar multiplication (`0x07`) | 125, 1,810 |
  | BN254 pairing (`0x08`) | 8,000 plus 7,400 per two pairs |
  | `Crypto.ed25519VerifyBare`, `Crypto.falconVerify`, `Crypto.vrfVerify` | 1,900, 1,700, 5,700 |

  See [bounded buffers, precompiles and call results](../evm/buffers-precompiles-calls.md) for the precompiles.
- **Inner transactions.** A group makes at most 256 inner transactions in all, so a loop of external calls or value
  transfers has a ceiling the EVM does not have.
- **Call depth.** Application calls nest at most 8 deep below the top-level call.
- **Re-entrancy.** A call that re-enters an application already running in the same call chain (A calls B, B calls
  A) aborts the whole transaction.
- **A failed inner call fails everything.** When a call to another contract fails, the whole transaction fails:
  `try`/`catch` cannot catch it and a low-level call never returns `false` for it.
- **Logs.** One application call logs at most 1,024 bytes in at most 32 log calls. Events and the ARC-4 return value
  share that space.
- **Memory.** Solidity memory lives in scratch slots: 20 KiB by default, at most 936 KiB with
  `--evm-memory-slots 234`, and never freed during a call. A call that allocates more fails at run time; a static
  allocation larger than the arena is a compile error. See
  [`--evm-memory-slots`](options.md#--evm-memory-slots-n).
- **Arguments.** A call carries at most 16 application arguments, each at most 4,096 bytes and 16,384 bytes in all.
  Under `--contract-abi evm` the whole ABI body travels in one argument, so it holds at most 4,096 bytes.
- **References.** A call must list the accounts, assets, applications and boxes it touches, and a transaction can
  list only a few: a call that touches many storage pages or accounts may need other transactions of its group to
  carry references. `algokit-utils` fills them in by simulating the call first.
- **Value.** `msg.value` and balances are in microAlgos (1 Algo = 10^6 microAlgos), and an amount is a `uint64`.

## Logic signatures

A [logic signature](logic-signatures.md) has its own limits: a program of at most 16,000 bytes, and 20,000 opcodes
for each transaction of its group, pooled over the group.
