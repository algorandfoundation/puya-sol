---
title: "Logic signatures"
description: "Compile a Solidity contract to an Algorand logic signature: what to write, what the compile produces, how to sign and use the program, and what it can and cannot read."
---

A logic signature is a stateless AVM program that approves or rejects a transaction. It has no storage and no
methods: it runs once for the transaction it signs, before the transaction takes effect, and the transaction is
valid only if the program ends with a nonzero value. It is used in two ways:

- **As a contract account.** The hash of the program is an Algorand address. Transactions sent from that address
  carry the program instead of a signature, and the program alone decides which of them are valid.
- **As a delegated signature.** An account signs the program once. Whoever holds the signed program can then send
  transactions from that account, and the network accepts those the program approves.

## Writing one

Inherit `LogicSig` from the [bundled library](avm-library.md) and give the contract one `external` or `public`
function that returns `bool`. That function's body becomes the program: `true` approves the transaction; `false`, a
failed `require` or any other failure rejects it. Its parameters, if it has any, are the transaction's
[arguments](#arguments). Mark it with the `logicsig` modifier; the mark is required when the contract has more than
one `external` or `public` function, and then exactly one may carry it. No compiler option is needed. The contract
builds as a logic signature under both ABI profiles, but under `--contract-abi evm` an entry with parameters is a
compile error, and so is every `Txn` or `Group` function that returns an account (`Txn.rekeyTo()`,
`Txn.closeRemainderTo()` and `Txn.assetCloseTo()` among them; the [library reference](avm-library.md) lists them).
A logic signature that checks those fields, as the examples below do, is built under the default profile.

```solidity
// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

import {LogicSig, Txn} from "libs/AVM.sol";

contract LowFeeOnly is LogicSig {
    function approve() external view logicsig returns (bool) {
        return Txn.fee() <= 1_000;
    }
}
```

Internal functions, constants and libraries can be used as in any contract. A contract with no such entry is a
compile error:

```text
error: contract `NoEntry` is LogicSig but has no single public/external entry that returns bool — mark exactly one
with the bundled `logicsig` modifier
```

## Arguments

A transaction approved by a logic signature can carry arguments next to the program (`args` of `LogicSigAccount` in
`py-algorand-sdk`). The entry function's parameters are those arguments, in order: parameter `i` is argument `i`,
encoded as the ARC-4 type an application method's parameter of the same Solidity type has
([how Solidity types appear in ARC-4](../getting-started/calling-and-testing.md#how-solidity-types-appear-in-arc-4)).
`uint8` to `uint64` are an 8-byte `uint64` whose declared width is checked, `int8` to `int64` the value's 64-bit two's
complement, a `uint256` 32 bytes, a `bytes32` 32, an `address` a 32-byte account, and a `bytes` or `string` a 2-byte
length followed by the bytes. An argument of the wrong length, a value outside its declared width, or a missing
argument fails the program and rejects the transaction; arguments past the last parameter are not read.

This program approves a payment from its account when the first argument is a preimage of a fixed SHA-256 hash, and
keeps the payment from closing or rekeying the account:

```solidity
// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

import {LogicSig, Txn} from "libs/AVM.sol";

contract HashLock is LogicSig {
    bytes32 constant DIGEST = 0x41ef4bb0b23661e66301aac36066912dac037827b4ae63a7b1165a5aa93ed4eb; // sha256("open sesame")

    function approve(bytes memory preimage) external view logicsig returns (bool) {
        return Txn.typeEnum() == 1 // pay
            && Txn.closeRemainderTo() == address(0)
            && Txn.rekeyTo() == address(0)
            && sha256(preimage) == DIGEST;
    }
}
```

```python
preimage = b"open sesame"
lsig = transaction.LogicSigAccount(open("out/HashLock.bin", "rb").read(),
                                   args=[len(preimage).to_bytes(2, "big") + preimage])
```

Under `--contract-abi evm` an entry with parameters is a compile error. The parameters there are the values the EVM
router decodes from calldata, not ARC-4 arguments, so the program is built under the default profile:

```text
error: the entry of logic signature `HashLock` takes parameters, which are the transaction's arguments as ARC-4
values: build it under the ARC-4 profile (the default), not --contract-abi evm
```

## What the compile produces

```bash
build/puya-sol --source LowFeeOnly.sol --output-dir out --puya-path puya/.venv/bin/puya
```

A logic signature produces two files instead of an application's five:

| File | What it is |
|---|---|
| `<Name>.teal` | The program as TEAL |
| `<Name>.bin` | The assembled program: the bytes that are signed, and whose hash is the contract account's address |

There is no clear program and no ARC-56 app spec. The run also writes `awst.json`, `options.json`,
`artifact-manifest.json` and `puya-sol.log`, as for any compile.

The program is a version 13 program, and its TEAL starts with `#pragma autosalt true`. From version 13 the network
rejects a logic signature whose address (the program's hash) is also a valid Ed25519 public key. When the hash of a
program is one, Puya appends a constant block (`intcblock 1 <salt>`, three bytes) that changes it, so the `.bin` is
always usable. The address is the hash of the `.bin` exactly: sign and deploy the `.bin` rather than assembling the
`.teal` again.

A logic signature program holds at most 16,000 bytes; a larger one compiles with a warning
(`LogicSig program <Name> is N bytes: ...`). A group carries 1,000 bytes of logic signature programs for each of its
transactions at no charge; each byte above that adds 0.0001 of the minimum fee to what the group must pay (a
1,507-byte program alone in its group needs 1,051 microAlgos where the minimum fee is 1,000).

## What a logic signature can use

A logic signature runs before its transaction and outside any application, so the AVM refuses the operations that
need an application: storage, logs, inner transactions, account balances, asset parameters, the round and the
timestamp. Puya reports each as a compile error, for example:

```text
error: The operation (global LatestTimestamp) is only allowed in smart contracts
```

| Available | Not available (compile error) |
|---|---|
| every function of `Txn` (the transaction the program approves) | every function of `Asset` (asset operations and reads) |
| every function of `Group` | `Global.currentApplicationId`, `currentApplicationAddress`, `creatorAddress`, `latestTimestamp`, `round`, `callerApplicationId` |
| the entry's parameters (the [arguments](#arguments)) | `Account.balance`, `Account.minBalance` |
| `Global.groupId`, `Global.opcodeBudget` | `Scratch.load`, `Scratch.loadBytes` (reading another transaction's scratch) |
| every function of `Crypto`, `Bits.bitLength`, `keccak256`, `sha256` | `msg.sender`, `block.timestamp`, `block.number` |
| `Scratch.store`, `loadSelf`, `storeBytes`, `loadBytesSelf` | state variables, `emit` |
| `require(condition)`, checked arithmetic, memory | `require(condition, "message")` (unless compiled with `--revert-strings strip`), `assert`, custom errors |

A failing `require` without a message or an arithmetic overflow ends the program with an AVM failure, which rejects
the transaction. With a message or a custom error the revert would log its data, and a failing `assert` would log
`Panic(0x01)`; a logic signature cannot log, so these do not compile (`The operation (log ...) is only allowed in
smart contracts`). Write an `assert` as a `require` without a message.

Logic signatures have their own opcode budget, separate from applications': 20,000 opcodes for each transaction of
the group, pooled over the group (320,000 for a group of 16). Every `Crypto` function fits in it.

## The fields a logic signature should check

A logic signature that approves payments or asset transfers decides where the account's whole balance can go: a
payment with `CloseRemainderTo` set closes the account and sends the rest of its Algos there, an asset transfer with
`AssetCloseTo` set sends the rest of the holding, and any transaction with `RekeyTo` set hands the account to another
key. Check `Txn.closeRemainderTo()`, `Txn.assetCloseTo()` and `Txn.rekeyTo()` against the zero address (or the
address you mean), as the hash lock above does; `Group.txnCloseRemainderTo(i)`, `Group.txnAssetCloseTo(i)` and
`Group.txnRekeyTo(i)` read them for the other transactions of the group.

## Example: calls of one application from a delegated account

This program approves only NoOp calls of application 1234 that do not rekey the account, pay a fee of at most 2,000
microAlgos and expire by round 60,000,000:

```solidity
// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

import {LogicSig, Txn} from "libs/AVM.sol";

/// Approves NoOp calls of one application, with no rekey and a capped fee, up to a last round.
contract CallOneApp is LogicSig {
    uint64 constant APP_ID = 1234;
    uint64 constant MAX_FEE = 2_000;
    uint64 constant LAST_ROUND = 60_000_000;

    function approve() external view logicsig returns (bool) {
        return Txn.typeEnum() == 6 // appl: an application call
            && Txn.applicationId() == APP_ID
            && Txn.onCompletion() == 0 // NoOp
            && Txn.rekeyTo() == address(0)
            && Txn.fee() <= MAX_FEE
            && Txn.lastValid() <= LAST_ROUND;
    }
}
```

An application call has no close-out field: with its type, application, completion and rekey field checked, the
only amount it takes from the account is its fee.

```bash
build/puya-sol --source CallOneApp.sol --output-dir out --puya-path puya/.venv/bin/puya
```

`out/CallOneApp.bin` is 98 bytes, and `out/CallOneApp.teal` holds each condition as one comparison; a condition that
does not hold ends the program with 0, which rejects the transaction:

```text
#pragma version 13
#pragma typetrack false
#pragma autosalt true

// <dir>/CallOneApp.sol:CallOneApp() -> uint64:
main:
    intcblock 0
    txn TypeEnum
    pushint 6
    ==
    bz main_else_body@3
    txn ApplicationID
    pushint 1234
    ==

main_after_if_else@4:
    bz main_else_body@6
    txn OnCompletion
    !

main_after_if_else@7:
    bz main_else_body@9
    txn RekeyTo
    pushbytes 0x0000000000000000000000000000000000000000000000000000000000000000
    ==

main_after_if_else@10:
    bz main_else_body@12
    txn Fee
    pushint 2000
    <=

main_after_if_else@13:
    bz main_else_body@15
    txn LastValid
    pushint 60000000
    <=
    return

main_else_body@15:
    intc_0 // 0
    return
...
```

With `py-algorand-sdk`, the account owner signs the program once and hands the signed program to whoever will send
the calls; that sender builds each call from the owner's account and attaches the signed program in place of a
signature:

```python
from algosdk import account, transaction
from algosdk.v2client import algod

client = algod.AlgodClient("a" * 64, "http://localhost:4001")
program = open("out/CallOneApp.bin", "rb").read()

# The owner signs the program once.
owner_key, owner = account.generate_account()  # in practice, the owner's existing key
delegated = transaction.LogicSigAccount(program)
delegated.sign(owner_key)

# Anyone holding `delegated` can now send the calls it approves from the owner's account.
call = transaction.ApplicationNoOpTxn(owner, client.suggested_params(), 1234)
client.send_transaction(transaction.LogicSigTransaction(call, delegated))
```

Used as a contract account instead, `transaction.LogicSigAccount(program).address()` is the account's address; fund
it, and send its transactions with `LogicSigTransaction(txn, transaction.LogicSigAccount(program))`. Either way,
every approved call pays its fee, up to 2,000 microAlgos, from the account, until round 60,000,000.
