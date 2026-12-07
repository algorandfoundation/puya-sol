---
title: "Address identity and native value transfer (EVM profile)"
description: "The EVM profile's 160-bit address namespace: exact identities, xchain accounts, native value transfer and `selfdestruct`."
---

## In short

- The EVM profile uses one 160-bit address namespace, so storage layouts, hashes and signatures match EVM byte for byte.
- An address is always an exact identity: an Ethereum address E, or an application's address (`bzero24 ++ appId`). An Algorand account has no 160-bit form and never becomes one.
- Every EVM-profile program uses the xchain account model: E controls the LogicSig account `A(E)`, and payments, balances and asset operations of E reach `A(E)`. The default template is xchain-accounts' `AlgoXEvmLsig`; `--xchain-template` replaces it.
- `msg.sender` is E for a call sent from `A(E)` with the owner claim, and the application's address for an application. For any other caller (an Algorand account) reading `msg.sender` reverts. In `libs/AVM.sol`, `Txn.sender()` is `msg.sender`, `Global.currentApplicationAddress()` is `address(this)`, and the reads that return other accounts are compile errors.
- Value sent to an application ID with no application succeeds but may be unrecoverable; check `to.code.length != 0` or keep an allowlist.
- `selfdestruct` never deletes the application: it pays out what is above the minimum balance (or closes an account that holds nothing else) and halts the call.

## Details

The EVM profile (`--contract-abi evm`) gives Solidity one 160-bit address
namespace: calldata addresses decode as 20 bytes zero-extended, and mapping keys
and keccak digests use the EVM 32-byte word form. This is what makes storage
layouts, hashes and signatures byte-exact against the EVM.

**An address names exactly one identity, and nothing is cut to fit.** The
values that enter the namespace are:

| Source | Value |
|---|---|
| calldata, return data, literals, `ecrecover`, `address(uint160(x))` | the 160-bit value itself (an Ethereum identity, or an application's address) |
| `address(this)`, contract values, `Global.currentApplicationAddress()` | the [application address](application-addresses.md) `bzero24 ++ appId` |
| `msg.sender` (and Yul `caller()`, `Txn.sender()`) | an application caller's address; E for a call sent from `A(E)` with the owner claim; for any other caller the read reverts |
| `Global.creatorAddress()`, `Group.txnSender/txnReceiver/txnAssetReceiver`, `Txn.rekeyTo()` | a compile error: an arbitrary Algorand account has no 160-bit form |

An Algorand account (an Ed25519 key, a multisig or another LogicSig) can still
call: it can deploy a contract and call functions that do not ask who the
caller is. Only reading its `msg.sender` reverts (`msg.sender: the caller is an
Algorand account with no 160-bit identity`), so no program ever holds, stores
or pays a value that stands for such an account without being it. Its users
call through an Ethereum key and `A(E)`, or use the ARC-4 profile, where an
address is the 32-byte account.

One shared payment boundary covers `transfer`, `send`, call-value payments
(including value-bearing Yul `call`), high-level `selfdestruct` beneficiaries
and child-application funding: an application's address pays its escrow, any
other 160-bit identity E pays `A(E)`.

A payment to a contract value the compiler knows is an application (the
target of a typed call, a contract created with `new`) goes to that
application's escrow. So does a payment to any address of the form
`bzero24 ++ itob(appId)`, checked when the call runs: such an address is
never paid as the account its 32 bytes would otherwise name. An
application ID with no application is an address without code: `transfer`,
`send`, low-level calls and `selfdestruct` pay its derived account
`sha512_256("appID" ++ itob(id))` (where the AVM keeps that application's
funds; any other use fails the lookup). This convention
applies in both ABI profiles. Zero remains the zero address, not application
ID zero. Every payment amount is checked before narrowing to AVM's uint64.

## Value sent to an application ID with no application

> **Funds sent this way may be unrecoverable.**

**Behaviour.** `transfer`, `send`, low-level calls (`.call`, `.call{value}`,
Yul `call`/`staticcall`) and `selfdestruct` whose target uses the
`bzero24 ++ appId` convention but names **no existing application** succeed and
pay `sha512_256("appID" ++ itob(appId))`, the account the AVM would use for that
application. This is solc's rule for an address without code: the call succeeds,
the value moves, no code runs. Typed calls (`C(a).f()`) and other uses of such an
address still revert, as solc's code-size check does.

**Why that account may be unrecoverable.** Application IDs come from the
chain's global creation counter, shared by assets and applications, so they are
not predictable and a contract cannot read the counter's current value
(`block BlkTxnCounter` gives only an earlier block's). The program therefore cannot tell these cases apart:

| The ID is | What happens to value paid there |
|---|---|
| a deleted application | locked for good (unless that application rekeyed its account before deletion; then the rekey target controls it) |
| an asset or other non-application object | locked for good: no application will ever have that ID |
| 255 or less, such as a precompile address `address(1)`…`address(9)` held in a variable | nothing is paid: the AVM refuses to look up an application ID that low, and the transaction fails |
| a small EVM address above that, such as `address(0x1234)` | that ID was allocated long ago (the counter is in the billions), so as above: locked |
| above the current counter | whoever creates the application that lands on that ID controls it; anyone can race for an ID close to the counter by creating objects |

This adds no new attack: whoever chooses the recipient (the contract's code,
its owner, or a caller of something like `withdraw(to)`) could already choose
any address, including their own. The risk is accidental loss, as with ETH sent
to an address nobody holds a key for. Contracts that must not send value to such
addresses should check `to.code.length != 0` or keep an allowlist.

**AVM requirements.** The first payment to an empty account must be at least
the minimum balance (0.1 ALGO) or the AVM rejects it, as for any empty account;
a zero value is sent as a zero-amount payment, which an empty account accepts. The target ID must be in the transaction's
foreign applications (needed to look it up and to pay its account), as for any
application target.

Direct typed, low-level Solidity, and Yul application calls validate this same
address convention; an unrelated address cannot select an application merely
by sharing its last eight bytes. Typed calls to invalid or nonexistent targets abort, as the EVM
reverts them; low-level calls to them succeed with no data, as on the EVM. Metadata queries instead return no
code. A runtime copy of `address(this)` resolves to the current application
for metadata, but AVM still rejects self inner transactions: only statically
resolved self calls run as self-calls.

`transfer`, `send` and empty-data calls with `{value: ...}` to an existing
application submit a grouped payment and zero-argument application call, executing
`receive()` or `fallback()` even at zero value. As on solc, an address without
code (an ordinary account, or an application ID with no application, paid at
its derived account) only receives the value, and `send` returns true. Receiver rejection aborts the
group (including `send`, which cannot catch an inner failure). These calls use
AVM fees/opcode budgets, not the EVM 2,300-gas stipend. Ordinary accounts receive
only a payment; child funding
and high-level `selfdestruct` payouts do not invoke receiver code.
High-level `selfdestruct` then halts like Yul `stop()`: nothing after it runs, in
any frame, and the call returns no data.

**What `selfdestruct(beneficiary)` does on AVM.** The application is never
deleted. Its program, global state and storage boxes stay, and later calls run
as before. This is post-Cancun EVM behaviour (EIP-6780), except that the EVM
still deletes a contract created in the same transaction.

The payout depends on what the application account holds:

| The application account holds | Payment to the beneficiary | Afterwards |
|---|---|---|
| nothing beyond the base minimum balance (no storage boxes, created applications or assets) | the whole balance, base minimum included: the account is closed to the beneficiary | the account has 0 ALGO. The next call that creates storage needs it funded again (no EVM analogue). |
| storage boxes, or anything else that raises its minimum balance | everything above the minimum balance (0 if nothing is above it) | the account keeps its minimum balance. It is locked by the boxes, so the beneficiary receives less than the whole balance. |

Since every storage write lives in a box, a contract that has written storage is
in the second row. No receiver code runs for the payment (as on EVM), and the
beneficiary address resolves like any payment receiver (application escrow,
a nonexistent application's derived account, or `A(E)`). Yul `selfdestruct` is unsupported (see the
[inline-Yul boundary](inline-yul-boundary.md)).

## The xchain account model

Each 20-byte Ethereum identity E owns the LogicSig account
`A(E) = sha512_256("Program" || template with E at the owner placeholder)`,
which only the holder of E's key can spend (see
github.com/algorandfoundation/xchain-accounts). `A(E)` is computed on chain
wherever it is needed, so there is no registry and nothing to set up before E
is paid.

- Payments to E go to `A(E)`.
- Account reads and asset operations name the same account: `e.balance`, Yul
  `balance(e)`, `Account.balance(e)`, `Account.minBalance(e)`,
  `Asset.balance(e, id)` and `Asset.transfer`/`Asset.freeze` with `e` read or
  move the funds of `A(E)`. One mapping serves them all: an application's
  address is its escrow, any other 160-bit identity is `A(E)`.
- A call sent from `A(E)` may claim its owner in its note: the note starts
  with `xchain:b` (an ARC-2 note:
  dapp `xchain`, format `b`) followed by the 20 owner bytes, and anything
  after them is free. The program checks that the claim's `A(E)` is
  `Txn.Sender` before anything else runs: on the create call, on a call with
  no arguments and on every function call, the constructor's included.
  A false claim fails the call, whether or not it reads `msg.sender`, and
  `msg.sender` is E for every call that passes. The application arguments
  stay the EVM call (`[selector, body]`), and a call with no arguments
  (`receive()`, `fallback()`) carries a claim the same way.
  The contract cannot recover E without the claim: the hash does not run
  backwards, and an application cannot see its caller's LogicSig.

**The default template** is `AlgoXEvmLsig` of xchain-accounts at commit
`ce3e1f46928f982f0c39332552c995e42f3754b3` (TEAL version 11, 158 bytes,
assembled with the placeholder `ee` x 20). It approves a transaction when its
argument 0 is a type byte `0x01` followed by the `r`, `s` and `v` (27 or 28) of a
secp256k1 signature that recovers to E, over the EIP-712 digest
`keccak256(0x1901 ++ domainSeparator ++ keccak256(typeHash ++ id))`, with domain
`EIP712Domain(string name,string version)` = ("Algorand x EVM", "1"), type
`Algorand Transaction(bytes32 Transaction ID)`, and `id` the transaction ID,
or the group ID when the group has more than one transaction. A wallet signs
it with `eth_signTypedData_v4`. The ID commits to every field of the
transaction (amounts, receivers, rekey and close-out fields, the genesis hash
and the validity rounds), so the signature authorizes exactly that
transaction, once, on one network; the wallet shows the user only the 32-byte
ID, not what the transaction does.

To call as E, a client assembles the template with E (or splices E into the
default bytes), sends the application call from `A(E)` with the note
`xchain:b` ++ E, and signs it as above. `A(E)` pays its own fees and
needs the minimum balance, like any account.

The template is pinned: `A(E)` is the exact program hash, so a different
template moves every account. `--xchain-template` replaces the default for one
build (a test can use a template that approves every transaction); a deployment that
changes templates moves every user's account. The compiler validates the hex
and that the placeholder occurs exactly once; it does not check what the
program approves.
The template must be a version 12 (or lower) program; the compiler refuses a
version 13+ template. From version 13 the node rejects a LogicSig whose program
hash is an Ed25519 point, and with a fixed template that is the case for about
half of all owners (51.7% of 2,000 random owners, measured): their accounts
could never sign. A version-12 LogicSig is not subject to that check, and the
application itself still targets AVM 13. Per-owner salting would lift the
restriction but needs the owner's salt in the claim and in payments.
Residual edge: an EVM identity with 12 leading zero bytes is
indistinguishable from the `bzero24 ++ appId` contract-value convention
(probability ~2^-96; such a receiver is treated as a contract).
