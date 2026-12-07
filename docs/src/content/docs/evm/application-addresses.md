---
title: "Application addresses"
description: "The `bzero24 ++ appId` address of a contract and how it maps to the application's escrow account."
---

## In short

- In both profiles a contract's Solidity address is `bzero24 ++ itob(appId)`; `address(this)`, contract values and an application `msg.sender` all use it, so comparisons, mapping keys and hashes agree.
- Where an address is used as an AVM account (payments, `.balance`, `Asset` operations), an application address resolves to the application's escrow.
- `transfer`, `send`, low-level calls and `selfdestruct` to an application ID with no application pay its derived account; those funds can be unrecoverable. An ID of 255 or less fails the transaction instead: the AVM refuses to look it up.
- In the ARC-4 profile `Txn.sender()` and `Global.currentApplicationAddress()` return raw AVM accounts (the escrow for an application), not Solidity addresses. In the EVM profile they are `msg.sender` and `address(this)`.
- Clients: in the ARC-4 profile an address whose first 24 bytes are zero is an application; in the EVM profile the same value is `uint160(appId)`.

## Details

In both ABI profiles an application has one Solidity address: 24 zero bytes
followed by its 8-byte big-endian application id, `bzero24 ++ itob(appId)`.
`address(this)`, `this`, `this.f.address`, Yul `address()`, contract values
(`new C()`, `C(a)`, stored contracts, `address(c)`) and `msg.sender` (Yul
`caller()`) of an application caller all use it, so comparisons, mapping
keys, hashes, `abi.encode` and arrays agree. In a delegate copy (delegatecall emulation under
`--delegate-calls` and `--delegatable`, self-calls) it is the storage application's address, as `address(this)` in a DELEGATECALL is
the caller's on EVM. The program running as its own application has its own address, which is the value a
proxy keeps in its ERC-1967 implementation slot. On EVM a contract address is not derived
from anything like an id; only the equalities between these values match it.

The application's AVM account is its escrow,
`sha512_256("appID" ++ itob(appId))`. Wherever a Solidity address reaches the
AVM as an account (payments, `transfer`/`send`, `selfdestruct` beneficiaries,
`.balance`, Yul `balance`, the `Asset` operations, `Account.balance` and
`Account.minBalance`), an application address resolves to its escrow; a
nonexistent application fails, except where solc moves value to an address
without code (`transfer`, `send`, low-level calls, `selfdestruct`), which pay
its derived account (see [Value sent to an application ID with no
application](address-identity-evm.md#value-sent-to-an-application-id-with-no-application): such funds
can be unrecoverable). An application id of 255 or less is the exception to
both: the AVM refuses to look it up, so the transaction fails whatever the
operation. That covers a precompile address held in a variable; a precompile
runs only when its address is a compile-time constant (see [Bounded buffers,
precompiles and call results](buffers-precompiles-calls.md)). In the ARC-4
profile the raw reads `Txn.sender()` and `Global.currentApplicationAddress()`
return AVM accounts, not Solidity addresses, so an application appears there
as its escrow. In the EVM profile an address is a 160-bit identity, so they
return `msg.sender` and `address(this)` instead, and the reads that return
other accounts are compile errors ([address identity](address-identity-evm.md)). `==`/`!=` compare
the bytes: such a read equals an escrow account and never an application's
Solidity address, whether it is written in the comparison or held in a
variable. Use `msg.sender` and `address(this)` to compare Solidity addresses.

`msg.sender` is the calling application's address when the call is sent by
that application's escrow (`Txn.Sender == CallerApplicationAddress`). A
delegate copy (self-calls, delegatecall emulation) sends as the storage
application's escrow and names the storage application first in the call's
`Applications`; the callee takes that application once its escrow
(`app_params_get AppAddress`) is the sender. Any other sender is its own
account in the ARC-4 profile. In the EVM profile it is the owner E of a verified
xchain claim, and for any other sender reading `msg.sender` reverts ([address
identity](address-identity-evm.md)).

What clients see (ARC-4 profile): getters, events and return values show an
application, including the contract itself, as `bzero24 ++ itob(appId)`, not
its escrow. An address whose first 24 bytes are zero and whose last 8 are not is an application (zero is the
zero address); its
account is `algosdk.logic.get_application_address(int.from_bytes(addr[24:], "big"))`.
Any other address is an account. In the EVM profile the same value is the
160-bit address `uint160(appId)`.
