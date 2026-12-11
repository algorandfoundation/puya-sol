"""Tests for the canonical AVM standard-library Solidity surface (libs/AVM.sol).

Each fixture imports the compiler's staged standard library, exercises one
method per AVM intrinsic the library wraps, and verifies
the runtime behavior matches the underlying AVM opcode. Expected values come from what the test sent (accounts,
fees, amounts, groups), from algod (rounds, timestamps, balances, assets) or from the opcode's definition, never from
a compile.

Categories:
    txn_global  — Txn / Global field reads (sender, fee, currentAppId, ...)
    crypto_group — Crypto (sha512_256, sha3_256, ed25519verify_bare) +
                    Group (gtxns Sender / Amount / ...)
    falcon_verify — Crypto.falconVerify of a valid signature, its key staged in scratch
    asa_lifecycle — ASA create / opt-in / transfer / balance / destroy
    txn_fields  — Txn (lease, id, rekeyTo, onCompletion, appArg), Global (creatorAddress, groupId),
                    Group (txnAssetAmount, txnAssetId, txnAssetReceiver)
    scratch_store — Scratch.store with the reads of what it wrote
    scratch_bytes — Scratch.storeBytes with Scratch.loadBytes from a later call of the group
    vrf_verify  — Crypto.vrfVerify
    int_math    — IntMath.sqrt (bsqrt) and IntMath.sqrt64 (sqrt)
"""
import base64
import hashlib
import json
import math
import os

import pytest
from algosdk import account, encoding, logic
from algosdk.atomic_transaction_composer import (
    AccountTransactionSigner, AtomicTransactionComposer, TransactionWithSigner)
from algosdk.transaction import (
    ApplicationCallTxn, ApplicationCreateTxn, ApplicationNoOpTxn, AssetConfigTxn, AssetTransferTxn, OnComplete,
    PaymentTxn, StateSchema, wait_for_confirmation)

from framework import as_int, as_bytes
from framework.call import _resolve_method

from pathlib import Path
from framework.revert import Trap
CONTRACTS = Path(__file__).parent / "contracts"


# ─── Transactions the tests build ──────────────────────────────────────────

ZERO_ADDRESS = encoding.encode_address(bytes(32))
ARC4_RETURN_PREFIX = bytes.fromhex("151f7c75")


def _address(value):
    """An `address` return as the base32 text of the account."""
    return value if isinstance(value, str) else encoding.encode_address(as_bytes(value))


def _submit(harness, app, signature, *arguments, before=(), fee=2000, **fields):
    """A method call built here, so that the test chooses the fields of the transaction (`fee`, and in `fields`:
    lease, rekey_to, accounts) and the transactions before it in its group (`before`: functions of (sender,
    suggested params with a flat fee of 2,000) that give a transaction, signed by the harness's account unless it
    comes as a TransactionWithSigner, or (signature, arguments) for another call of `app`). Returns (the composer's
    response: the ABI results of the group's calls and the confirmed round, the call's transaction as submitted)."""
    localnet = harness.localnet
    sender = localnet.account.address
    signer = AccountTransactionSigner(localnet.account.private_key)

    def params(flat_fee=2000):
        suggested = localnet.suggested_params()
        suggested.flat_fee = True
        suggested.fee = flat_fee
        return suggested

    composer = AtomicTransactionComposer()

    def add_call(call_signature, call_arguments, call_fee=2000, **call_fields):
        composer.add_method_call(
            app_id=app.app_id, method=_resolve_method(app.app_spec, call_signature), sender=sender,
            sp=params(call_fee), signer=signer, method_args=list(call_arguments), note=os.urandom(8), **call_fields)

    for earlier in before:
        if callable(earlier):
            built = earlier(sender, params())
            composer.add_transaction(built if isinstance(built, TransactionWithSigner)
                                     else TransactionWithSigner(built, signer))
        else:
            add_call(*earlier)
    add_call(signature, arguments, fee, **fields)
    transaction = composer.build_group()[-1].txn
    return composer.execute(localnet.algod, 4), transaction


def _call(harness, app, signature, *arguments, **options):
    """`_submit`, returning (the call's ABI return value, its transaction as submitted)."""
    response, transaction = _submit(harness, app, signature, *arguments, **options)
    return response.abi_results[-1].return_value, transaction


def _payment(sender, params):
    return PaymentTxn(sender, params, sender, 0, note=os.urandom(8))


def _confirm(harness, transaction):
    """Send a transaction of the harness's account; its confirmed pending-transaction record."""
    localnet = harness.localnet
    return wait_for_confirmation(
        localnet.algod, localnet.algod.send_transaction(transaction.sign(localnet.account.private_key)), 4)


def _fresh_account(harness, microalgos=1_000_000):
    """A new account the harness's account funds with `microalgos`: (its address, its private key)."""
    key, address = account.generate_account()
    _confirm(harness, PaymentTxn(harness.localnet.account.address, harness.localnet.suggested_params(), address,
                                 microalgos, note=os.urandom(8)))
    return address, key


def _opt_in(harness, address, key, asset):
    """`address` opts into `asset`, paying a flat fee of 1,000."""
    algod = harness.localnet.algod
    params = harness.localnet.suggested_params()
    params.flat_fee = True
    params.fee = 1000
    opt_in = AssetTransferTxn(address, params, address, 0, asset, note=os.urandom(8))
    wait_for_confirmation(algod, algod.send_transaction(opt_in.sign(key)), 4)


def _test_asset(harness):
    """A fresh asset of 1,000 units held by the test account."""
    localnet = harness.localnet
    sender = localnet.account.address
    create = AssetConfigTxn(sender, localnet.suggested_params(), total=1000, decimals=0, default_frozen=False,
                            unit_name="FLD", asset_name="field probe", manager=sender, reserve=sender,
                            strict_empty_address_check=False, note=os.urandom(8))
    return _confirm(harness, create)["asset-index"]


def _budget_helper(harness):
    """A transaction for `before`: a call of the LocalNet's budget helper, which does nothing (3 opcodes) and adds
    700 to the group's opcode budget."""
    helper = harness.localnet.budget_helper_id
    return lambda sender, params: ApplicationNoOpTxn(sender, params, helper, note=os.urandom(8))


# An application that calls application btoi(ApplicationArgs[0]) with ApplicationArgs[1] (a method selector) in an
# inner transaction and logs that call's last log, its ARC-4 return.
CALLER_TEAL = """#pragma version 10
txn ApplicationID
bz created
itxn_begin
int appl
itxn_field TypeEnum
txna ApplicationArgs 0
btoi
itxn_field ApplicationID
txna ApplicationArgs 1
itxn_field ApplicationArgs
int 0
itxn_field Fee
itxn_submit
itxn LastLog
log
created:
int 1
"""


def _caller(harness):
    """A new application of CALLER_TEAL, its account funded: its id."""
    localnet = harness.localnet
    sender = localnet.account.address
    create = ApplicationCreateTxn(sender, localnet.suggested_params(), OnComplete.NoOpOC,
                                  localnet.assemble(CALLER_TEAL), localnet.assemble("#pragma version 10\nint 1"),
                                  StateSchema(0, 0), StateSchema(0, 0), note=os.urandom(8))
    caller = _confirm(harness, create)["application-index"]
    _confirm(harness, PaymentTxn(sender, localnet.suggested_params(), logic.get_application_address(caller),
                                 100_000, note=os.urandom(8)))
    return caller


def _from_caller(harness, caller, app, signature):
    """The ARC-4 return value bytes of `signature` (a method without arguments) of `app`, called by application
    `caller` in an inner transaction."""
    localnet = harness.localnet
    params = localnet.suggested_params()
    params.flat_fee = True
    params.fee = 2000  # the inner call's fee too
    call = ApplicationCallTxn(localnet.account.address, params, caller, OnComplete.NoOpOC,
                              app_args=[app.app_id.to_bytes(8, "big"),
                                        _resolve_method(app.app_spec, signature).get_selector()],
                              foreign_apps=[app.app_id], note=os.urandom(8))
    logged = base64.b64decode(_confirm(harness, call)["logs"][-1])
    assert logged[:4] == ARC4_RETURN_PREFIX
    return logged[4:]


# ─── Txn / Global / Group field reads ──────────────────────────────────────

def test_txn_sender(harness):
    """Txn.sender() is the account that signed the call: the harness's account."""
    app = harness.compile_and_deploy(CONTRACTS / "txn_global.sol")
    assert _address(harness.call(app, "txnSender()").abi_return) == harness.localnet.account.address


def test_txn_application_id(harness):
    """Txn.applicationId() returns the called app's id."""
    app = harness.compile_and_deploy(CONTRACTS / "txn_global.sol")
    r = harness.call(app, "txnApplicationId()")
    assert as_int(r.abi_return) == app.app_id


def test_txn_type_enum(harness):
    """Txn.typeEnum() returns 6 (appl) for app-call txns."""
    app = harness.compile_and_deploy(CONTRACTS / "txn_global.sol")
    r = harness.call(app, "txnTypeEnum()")
    assert as_int(r.abi_return) == 6  # appl


def test_global_current_application_id(harness):
    """Global.currentApplicationId() returns this app's id."""
    app = harness.compile_and_deploy(CONTRACTS / "txn_global.sol")
    r = harness.call(app, "globAppId()")
    assert as_int(r.abi_return) == app.app_id


def test_global_current_application_address(harness):
    """Global.currentApplicationAddress() is the address of the deployed application's account."""
    app = harness.compile_and_deploy(CONTRACTS / "txn_global.sol")
    r = harness.call(app, "globAppAddr()")
    assert _address(r.abi_return) == logic.get_application_address(app.app_id)


def test_global_round(harness):
    """Global.round() (`global Round`) is the round of the block that holds the call: the confirmed round algod
    reports for it."""
    app = harness.compile_and_deploy(CONTRACTS / "txn_global.sol")
    for _ in range(2):
        response = _submit(harness, app, "globRound()")[0]
        assert as_int(response.abi_results[-1].return_value) == response.confirmed_round


def test_global_opcode_budget(harness):
    """Global.opcodeBudget() (`global OpcodeBudget`) is the budget the group has left at the read. What a program
    spends before the read depends on the compiled program, so the test asserts what the AVM guarantees, not a value:
    alone in its group the call starts with 700 and has spent part of it at the read; the same call first in a group
    of two application calls reads 700 more (the pool is 700 per application call); the second call of that group
    reads less than the first (the first spent the rest of its program from the same pool)."""
    app = harness.compile_and_deploy(CONTRACTS / "txn_global.sol")
    alone = as_int(_call(harness, app, "globBudget()")[0])
    assert 0 < alone < 700
    response, _ = _submit(harness, app, "globBudget()", before=[("globBudget()", ())])
    first, second = (as_int(result.return_value) for result in response.abi_results)
    assert first == alone + 700
    assert 0 < second < first


def test_global_latest_timestamp(harness):
    """Global.latestTimestamp() (`global LatestTimestamp`) is the timestamp of the latest committed block, the one
    before the call's block (the evaluator reads the previous block header), as algod reports it."""
    app = harness.compile_and_deploy(CONTRACTS / "txn_global.sol")
    response, _ = _submit(harness, app, "globTimestamp()")
    previous = harness.localnet.algod.block_info(round_num=response.confirmed_round - 1)["block"]
    assert as_int(response.abi_results[-1].return_value) == previous.get("ts", 0)


def test_group_size_single_call(harness):
    """Group.size() == 1 for stand-alone calls."""
    app = harness.compile_and_deploy(CONTRACTS / "txn_global.sol")
    r = harness.call(app, "groupSize()")
    assert as_int(r.abi_return) == 1


def test_txn_fee(harness):
    """Txn.fee() is the Fee the test set on the call."""
    app = harness.compile_and_deploy(CONTRACTS / "txn_global.sol")
    returned, transaction = _call(harness, app, "txnFee()", fee=3_210)
    assert transaction.fee == 3_210 and as_int(returned) == 3_210


def test_txn_first_valid(harness):
    """Txn.firstValid() is the FirstValid round of the test's transaction."""
    app = harness.compile_and_deploy(CONTRACTS / "txn_global.sol")
    returned, transaction = _call(harness, app, "txnFirstValid()")
    assert as_int(returned) == transaction.first_valid_round


def test_txn_num_app_args(harness):
    """Txn.numAppArgs() is NumAppArgs of the call: an ARC-4 call of a method without arguments carries its selector
    alone."""
    app = harness.compile_and_deploy(CONTRACTS / "txn_global.sol")
    returned, transaction = _call(harness, app, "txnNumAppArgs()")
    assert len(transaction.app_args) == 1 and as_int(returned) == 1


def test_txn_group_index_and_group_size(harness):
    """Txn.groupIndex() (`txn GroupIndex`) is the call's position in the group the test built,
    Group.size() (`global GroupSize`) the number of its transactions: 0 alone, then behind one and two payments."""
    app = harness.compile_and_deploy(CONTRACTS / "txn_global.sol")
    assert as_int(_call(harness, app, "txnGroupIndex()")[0]) == 0
    for before in ([_payment], [_payment, _payment]):
        assert as_int(_call(harness, app, "txnGroupIndex()", before=before)[0]) == len(before)
        assert as_int(_call(harness, app, "groupSize()", before=before)[0]) == len(before) + 1


def test_global_caller_application_id(harness):
    """Global.callerApplicationId() (`global CallerApplicationID`) is 0 in a top-level call and the calling
    application's id in an inner call; Txn.sender() of that inner call is the calling application's address."""
    app = harness.compile_and_deploy(CONTRACTS / "txn_global.sol")
    assert as_int(_call(harness, app, "globCallerAppId()")[0]) == 0
    caller = _caller(harness)
    assert int.from_bytes(_from_caller(harness, caller, app, "globCallerAppId()"), "big") == caller
    assert encoding.encode_address(_from_caller(harness, caller, app, "txnSender()")) \
        == logic.get_application_address(caller)


def test_account_balance_and_min_balance(harness):
    """Account.balance(a) (`balance`) and Account.minBalance(a) (`min_balance`) are the account's balance and minimum
    balance in microAlgos, as algod reports them: for a new account, the 1,000,000 the test sent it and the base
    100,000; after it opts into an asset with a fee of 1,000, 999,000 and 200,000 (100,000 per asset held)."""
    app = harness.compile_and_deploy(CONTRACTS / "txn_global.sol")
    holder, key = _fresh_account(harness, 1_000_000)

    def read():
        balance = as_int(_call(harness, app, "accountBalance(address)", holder, accounts=[holder])[0])
        minimum = as_int(_call(harness, app, "accountMinBalance(address)", holder, accounts=[holder])[0])
        info = harness.localnet.algod.account_info(holder)
        assert (balance, minimum) == (info["amount"], info["min-balance"])
        return balance, minimum

    assert read() == (1_000_000, 100_000)
    _opt_in(harness, holder, key, _test_asset(harness))
    assert read() == (999_000, 200_000)


# ─── Crypto: hash functions ────────────────────────────────────────────────

def test_crypto_sha512_256(harness):
    """Crypto.sha512_256(data) == SHA-512/256(data)."""
    app = harness.compile_and_deploy(CONTRACTS / "crypto_group.sol")
    data = b"hello world"
    r = harness.call(app, "sha512(bytes)", data)
    expected = hashlib.new("sha512_256", data).digest()
    assert bytes(r.abi_return) == expected


def test_crypto_sha3_256(harness):
    """Crypto.sha3_256(data) == SHA-3-256(data) (NOT keccak256)."""
    app = harness.compile_and_deploy(CONTRACTS / "crypto_group.sol")
    data = b"hello world"
    r = harness.call(app, "sha3(bytes)", data)
    expected = hashlib.sha3_256(data).digest()
    assert bytes(r.abi_return) == expected


def test_crypto_ed25519_verify_known_vector(harness):
    """Crypto.ed25519VerifyBare against a known test vector (NaCl/libsodium RFC 8032)."""
    try:
        from nacl.signing import SigningKey
    except ImportError:
        pytest.skip("PyNaCl not available")

    app = harness.compile_and_deploy(CONTRACTS / "crypto_group.sol")
    sk = SigningKey.generate()
    pk = sk.verify_key
    message = b"hello world"
    signed = sk.sign(message)
    signature = signed.signature
    pub = bytes(pk)
    r = harness.call(app, "ed25519(bytes,bytes,bytes)", message, signature, pub)
    assert r.abi_return is True

    # And a tampered signature fails
    bad_sig = bytearray(signature)
    bad_sig[0] ^= 0xFF
    r2 = harness.call(app, "ed25519(bytes,bytes,bytes)", message, bytes(bad_sig), pub)
    assert r2.abi_return is False


def test_crypto_falcon_verify_rejects_bad_pubkey_size(harness):
    """Crypto.falconVerify reverts on wrong pubkey size.

    AVM's falcon_verify (deterministic Falcon-1024) expects a 1,793-byte pubkey. Passing
    a smaller payload should produce a runtime error from the opcode.
    """
    app = harness.compile_and_deploy(CONTRACTS / "crypto_group.sol")
    bad_pub = bytes(897)  # too small: a Falcon-512 key's size
    bad_sig = bytes(666)
    r = harness.call(app, "falcon(bytes,bytes,bytes)", b"hello", bad_sig, bad_pub, allow_revert=True)
    assert r.reverted


# A deterministic Falcon-1024 key, message and signature: the file says how they were made.
FALCON = json.loads((Path(__file__).parent / "falcon_det1024.json").read_text())


def _falcon(harness, app, message, signature, public_key):
    """Crypto.falconVerify(message, signature, public_key) in a group of four budget-helper calls, the call that
    stages the key in scratch (index 4) and the verifying call: 6 x 700 of budget for falcon_verify's 1,700."""
    staged = ("stageKey(bytes)", (public_key,))
    return _call(harness, app, "verify(uint64,bytes,bytes)", 4, message, signature,
                 before=[_budget_helper(harness)] * 4 + [staged])[0]


def test_crypto_falcon_verify_accepts_a_valid_signature(harness):
    """Crypto.falconVerify (`falcon_verify`) is true for a signature of the message under the key, and false once
    the message or the signature differs by one bit (an invalid signature is false, not a failure)."""
    app = harness.compile_and_deploy(CONTRACTS / "falcon_verify.sol")
    message, public_key, signature = (bytes.fromhex(FALCON[part]) for part in ("message", "public_key", "signature"))
    assert len(public_key) == 1793
    assert _falcon(harness, app, message, signature, public_key) is True
    assert _falcon(harness, app, bytes([message[0] ^ 1]) + message[1:], signature, public_key) is False
    assert _falcon(harness, app, message, signature[:-1] + bytes([signature[-1] ^ 1]), public_key) is False


# ─── Group: gtxns field reads ──────────────────────────────────────────────

def test_group_gtxn_sender(harness):
    """Group.txnSender(i) is Sender of transaction i: the harness's account for the call alone, and in a group the
    account that signed each transaction (a new account's payment at 0, the harness's call at 1)."""
    app = harness.compile_and_deploy(CONTRACTS / "crypto_group.sol")
    caller = harness.localnet.account.address
    assert _address(_call(harness, app, "gtxnSender(uint64)", 0)[0]) == caller
    other, key = _fresh_account(harness)

    def payment(sender, params):
        return TransactionWithSigner(PaymentTxn(other, params, other, 0, note=os.urandom(8)),
                                     AccountTransactionSigner(key))

    assert _address(_call(harness, app, "gtxnSender(uint64)", 0, before=[payment])[0]) == other
    assert _address(_call(harness, app, "gtxnSender(uint64)", 1, before=[payment])[0]) == caller


def test_group_gtxn_type(harness):
    """Group.txnTypeEnum(i) is TypeEnum of transaction i: 6 (appl) for the call, 1 (pay) for a payment before it."""
    app = harness.compile_and_deploy(CONTRACTS / "crypto_group.sol")
    r = harness.call(app, "gtxnType(uint64)", 0)
    assert as_int(r.abi_return) == 6
    assert as_int(_call(harness, app, "gtxnType(uint64)", 0, before=[_payment])[0]) == 1


def test_group_gtxn_fee(harness):
    """Group.txnFee(i) is Fee of transaction i as the test set it: 2,000 on the call alone, 1,234 on a payment
    before it and 3,210 on the call behind that payment."""
    app = harness.compile_and_deploy(CONTRACTS / "crypto_group.sol")
    assert as_int(_call(harness, app, "gtxnFee(uint64)", 0)[0]) == 2_000

    def payment(sender, params):
        params.fee = 1_234
        return PaymentTxn(sender, params, sender, 0, note=os.urandom(8))

    assert as_int(_call(harness, app, "gtxnFee(uint64)", 0, before=[payment])[0]) == 1_234
    assert as_int(_call(harness, app, "gtxnFee(uint64)", 1, before=[payment], fee=3_210)[0]) == 3_210


def test_group_gtxn_receiver_and_amount(harness):
    """Group.txnReceiver(i) and Group.txnAmount(i) are Receiver and Amount of transaction i: those of a payment the
    test places before the call, and the zero address and 0 for a transaction that is no payment (the call)."""
    app = harness.compile_and_deploy(CONTRACTS / "crypto_group.sol")
    _, receiver = account.generate_account()

    def payment(sender, params):
        return PaymentTxn(sender, params, receiver, 123_456, note=os.urandom(8))

    assert _address(_call(harness, app, "gtxnReceiver(uint64)", 0, before=[payment])[0]) == receiver
    assert as_int(_call(harness, app, "gtxnAmount(uint64)", 0, before=[payment])[0]) == 123_456
    assert _address(_call(harness, app, "gtxnReceiver(uint64)", 1, before=[payment])[0]) == ZERO_ADDRESS
    assert as_int(_call(harness, app, "gtxnAmount(uint64)", 1, before=[payment])[0]) == 0


# ─── ASA lifecycle: create / opt-in / transfer / balance / destroy ──────────

def test_asa_create_returns_id(harness):
    """Asset.create returns the id of the asset its inner transaction created: algod has that asset, created by the
    application with the fixture's total, decimals, name and unit name, unfrozen, the application in its four
    roles (as libs/AVM.sol documents); the stored copy (`createdAsa`) and Asset.totalSupply agree."""
    app = harness.compile_and_deploy(
        CONTRACTS / "asa_lifecycle.sol",
        postinit_inner_txns=1,  # __postInit might submit itxns
    )
    r = harness.call(app, "createIt()", extra_fee=2_000)
    asa_id = as_int(r.abi_return)
    application = logic.get_application_address(app.app_id)
    params = harness.localnet.algod.asset_info(asa_id)["params"]
    assert (params["creator"], params["total"], params["decimals"], params["name"], params["unit-name"]) \
        == (application, 1000, 0, "Test Token", "TEST")
    assert not params.get("default-frozen", False)
    assert [params.get(role) for role in ("manager", "reserve", "freeze", "clawback")] == [application] * 4
    assert as_int(harness.call(app, "createdAsa()").abi_return) == asa_id

    # Total supply matches what we minted
    r = harness.call(app, "totalSupplyOf(uint64)", asa_id)
    assert as_int(r.abi_return) == 1000


def test_asa_balance_of_self_after_create(harness):
    """Right after Asset.create the contract holds all units (manager-mint
    pattern: total supply lands in the contract's reserve, which IS the
    contract itself in our Asset.create impl)."""
    app = harness.compile_and_deploy(CONTRACTS / "asa_lifecycle.sol")
    r = harness.call(app, "createIt()", extra_fee=2_000)
    asa_id = as_int(r.abi_return)

    r = harness.call(app, "balanceOfSelf(uint64)", asa_id)
    assert as_int(r.abi_return) == 1000


def test_asa_destroy_removes_asset(harness):
    """After Asset.destroy, totalSupplyOf the (now-deleted) id returns 0
    (asset_params_get default for non-existent asset)."""
    app = harness.compile_and_deploy(CONTRACTS / "asa_lifecycle.sol")
    r = harness.call(app, "createIt()", extra_fee=2_000)
    asa_id = as_int(r.abi_return)

    # Verify it exists, then destroy
    assert as_int(harness.call(app, "totalSupplyOf(uint64)", asa_id).abi_return) == 1000

    harness.call(app, "destroyIt(uint64)", asa_id, extra_fee=2_000)

    # After destroy: 0
    assert as_int(harness.call(app, "totalSupplyOf(uint64)", asa_id).abi_return) == 0


def test_asa_transfer_and_balance_of(harness):
    """Asset.transfer from the application moves the amount the test asks for to the receiver; Asset.balance(holder,
    asset) is the holder's AssetHolding amount as algod reports it, and 0 for an account that does not hold the
    asset."""
    app = harness.compile_and_deploy(CONTRACTS / "asa_lifecycle.sol")
    asa_id = as_int(harness.call(app, "createIt()", extra_fee=2_000).abi_return)
    holder, key = _fresh_account(harness)
    assert as_int(harness.call(app, "balanceOf(address,uint64)", holder, asa_id).abi_return) == 0
    _opt_in(harness, holder, key, asa_id)
    harness.call(app, "sendTo(uint64,address,uint64)", asa_id, holder, 250, extra_fee=2_000)
    assert harness.localnet.algod.account_asset_info(holder, asa_id)["asset-holding"]["amount"] == 250
    assert as_int(harness.call(app, "balanceOf(address,uint64)", holder, asa_id).abi_return) == 250
    assert as_int(harness.call(app, "balanceOfSelf(uint64)", asa_id).abi_return) == 750


def test_asa_opt_in_self(harness):
    """Asset.optIn opts the application into an asset another account created: Asset.balance is 0 before it,
    algod shows the application holding 0 units after it, and the 5 units the test then sends count."""
    app = harness.compile_and_deploy(CONTRACTS / "asa_lifecycle.sol")
    asset = _test_asset(harness)
    application = logic.get_application_address(app.app_id)
    assert as_int(harness.call(app, "balanceOfSelf(uint64)", asset).abi_return) == 0
    harness.call(app, "optInSelf(uint64)", asset, extra_fee=2_000)
    assert harness.localnet.algod.account_asset_info(application, asset)["asset-holding"]["amount"] == 0
    _confirm(harness, AssetTransferTxn(harness.localnet.account.address, harness.localnet.suggested_params(),
                                       application, 5, asset, note=os.urandom(8)))
    assert as_int(harness.call(app, "balanceOfSelf(uint64)", asset).abi_return) == 5


# ─── Fields of the transaction, of its group and of the creation ───────────

def test_txn_lease(harness):
    """Txn.lease() is the transaction's Lease: 32 zero bytes when it sets none, else the 32 bytes it set."""
    app = harness.compile_and_deploy(CONTRACTS / "txn_fields.sol")
    assert as_bytes(harness.call(app, "lease()").abi_return) == bytes(32)
    lease = os.urandom(32)  # fresh: a confirmed lease excludes the same (sender, lease) until its last valid round
    returned, _ = _call(harness, app, "lease()", lease=lease)
    assert as_bytes(returned) == lease


def test_txn_id(harness):
    """Txn.id() is the 32-byte hash that the transaction id spells in base32."""
    app = harness.compile_and_deploy(CONTRACTS / "txn_fields.sol")
    returned, transaction = _call(harness, app, "txnId()")
    assert as_bytes(returned) == base64.b32decode(transaction.get_txid() + "====")
    grouped, transaction = _call(harness, app, "txnId()", before=[_payment])
    assert as_bytes(grouped) == base64.b32decode(transaction.get_txid() + "====")


def test_txn_rekey_to(harness):
    """Txn.rekeyTo() is the transaction's RekeyTo: the zero address when it rekeys nothing. Rekeying the sender
    to its own address leaves the account as it is and shows the field."""
    app = harness.compile_and_deploy(CONTRACTS / "txn_fields.sol")
    assert _address(harness.call(app, "rekeyTo()").abi_return) == ZERO_ADDRESS
    sender = harness.localnet.account.address
    returned, _ = _call(harness, app, "rekeyTo()", rekey_to=sender)
    assert _address(returned) == sender


def test_txn_on_completion(harness):
    """Txn.onCompletion() is 0 (NoOp) in an ordinary call; the router takes no other completion for a method."""
    app = harness.compile_and_deploy(CONTRACTS / "txn_fields.sol")
    assert as_int(harness.call(app, "onCompletion()").abi_return) == 0


def test_txn_app_arg(harness):
    """Txn.appArg(i) is ApplicationArgs[i] of the call: the ARC-4 method selector, then each argument in its ARC-4
    encoding (a uint64 is 8 big-endian bytes). An index past the last argument fails the program."""
    app = harness.compile_and_deploy(CONTRACTS / "txn_fields.sol")
    selector = _resolve_method(app.app_spec, "appArg(uint64)").get_selector()
    assert as_bytes(harness.call(app, "appArg(uint64)", 0).abi_return) == selector
    assert as_bytes(harness.call(app, "appArg(uint64)", 1).abi_return) == (1).to_bytes(8, "big")
    harness.call(app, "appArg(uint64)", 2, expect_revert=Trap("invalid applicationargs index 2"))


def test_global_creator_address(harness):
    """Global.creatorAddress() is the account that sent the creating transaction: the harness's account."""
    app = harness.compile_and_deploy(CONTRACTS / "txn_fields.sol")
    assert _address(harness.call(app, "creator()").abi_return) == harness.localnet.account.address


def test_global_group_id(harness):
    """Global.groupId() is the Group field the transactions of one group share; 32 zero bytes outside a group."""
    app = harness.compile_and_deploy(CONTRACTS / "txn_fields.sol")
    alone, transaction = _call(harness, app, "groupId()")
    assert transaction.group is None and as_bytes(alone) == bytes(32)
    grouped, transaction = _call(harness, app, "groupId()", before=[_payment])
    assert len(transaction.group) == 32 and as_bytes(grouped) == transaction.group


def test_group_txn_asset_amount_and_id(harness):
    """Group.txnAssetAmount(i) and Group.txnAssetId(i) are AssetAmount and XferAsset of transaction i: those of
    an asset transfer placed before the call, and 0 for a transaction that is no asset transfer (the call)."""
    app = harness.compile_and_deploy(CONTRACTS / "txn_fields.sol")
    asset = _test_asset(harness)

    def transfer(sender, params):
        return AssetTransferTxn(sender, params, sender, 7, asset, note=os.urandom(8))

    assert as_int(_call(harness, app, "assetAmount(uint64)", 0, before=[transfer])[0]) == 7
    assert as_int(_call(harness, app, "assetId(uint64)", 0, before=[transfer])[0]) == asset
    assert as_int(_call(harness, app, "assetAmount(uint64)", 1, before=[transfer])[0]) == 0
    assert as_int(_call(harness, app, "assetId(uint64)", 1, before=[transfer])[0]) == 0
    assert as_int(harness.call(app, "assetAmount(uint64)", 0).abi_return) == 0
    assert as_int(harness.call(app, "assetId(uint64)", 0).abi_return) == 0


def test_group_txn_asset_receiver(harness):
    """Group.txnAssetReceiver(i) is AssetReceiver of transaction i: the account an asset transfer placed before the
    call sends to (a new account: neither the caller nor the application), and the zero address for a transaction
    that is no asset transfer (the call, or a payment)."""
    app = harness.compile_and_deploy(CONTRACTS / "txn_fields.sol")
    asset = _test_asset(harness)
    receiver, key = _fresh_account(harness)
    _opt_in(harness, receiver, key, asset)

    def transfer(sender, params):
        return AssetTransferTxn(sender, params, receiver, 7, asset, note=os.urandom(8))

    assert _address(_call(harness, app, "assetReceiver(uint64)", 0, before=[transfer])[0]) == receiver
    assert _address(_call(harness, app, "assetReceiver(uint64)", 1, before=[transfer])[0]) == ZERO_ADDRESS
    assert _address(_call(harness, app, "assetReceiver(uint64)", 0, before=[_payment])[0]) == ZERO_ADDRESS


# ─── Scratch.store and Scratch.storeBytes ──────────────────────────────────

SLOT = 100  # outside the slots the compiler uses (the list is in libs/AVM.sol)


def test_scratch_store_is_read_back_in_the_transaction(harness):
    """Scratch.store(slot, value) writes the transaction's scratch slot (`stores`): Scratch.loadSelf reads the
    value back, the last store wins, the full uint64 range is kept, and a slot past 255 fails the program."""
    app = harness.compile_and_deploy(CONTRACTS / "scratch_store.sol")
    assert as_int(harness.call(app, "storeThenLoad(uint64,uint64)", SLOT, 7).abi_return) == 7
    assert [as_int(v) for v in harness.call(app, "storeTwice(uint64,uint64,uint64)", SLOT, 3, 2**64 - 1).abi_return] \
        == [3, 2**64 - 1]
    assert as_int(harness.call(app, "storeThenLoad(uint64,uint64)", 255, 5).abi_return) == 5
    harness.call(app, "storeThenLoad(uint64,uint64)", 256, 5, expect_revert=Trap("invalid scratch index 256"))


def test_scratch_store_is_scoped_to_its_transaction(harness):
    """Scratch space belongs to one transaction and starts at 0: a later call does not see an earlier call's
    store, in another group or in the same one, except through Scratch.load of that transaction (`gloadss`)."""
    app = harness.compile_and_deploy(CONTRACTS / "scratch_store.sol")
    harness.call(app, "store(uint64,uint64)", SLOT, 9)
    assert as_int(harness.call(app, "loadSelf(uint64)", SLOT).abi_return) == 0
    stored = ("store(uint64,uint64)", (SLOT, 9))
    assert as_int(_call(harness, app, "loadSelf(uint64)", SLOT, before=[stored])[0]) == 0
    assert as_int(_call(harness, app, "loadFrom(uint64,uint64)", 0, SLOT, before=[stored])[0]) == 9
    assert as_int(_call(harness, app, "loadFrom(uint64,uint64)", 0, SLOT + 1, before=[stored])[0]) == 0


def test_scratch_load_bytes_reads_an_earlier_call_of_the_group(harness):
    """Scratch.loadBytes(i, slot) (`gloadss`) is the bytes value that application call i of the group stored in its
    slot with Scratch.storeBytes: those bytes exactly, empty ones included, with other transactions between the two
    calls. A call cannot read its own slots that way: index 0 alone fails the program."""
    app = harness.compile_and_deploy(CONTRACTS / "scratch_bytes.sol")
    value = bytes(range(70))  # more than two 32-byte words
    stored = ("storeBytes(uint64,bytes)", (SLOT, value))
    assert as_bytes(_call(harness, app, "loadBytesFrom(uint64,uint64)", 0, SLOT, before=[stored])[0]) == value
    assert as_bytes(_call(harness, app, "loadBytesFrom(uint64,uint64)", 0, SLOT,
                          before=[stored, _payment])[0]) == value
    empty = ("storeBytes(uint64,bytes)", (SLOT, b""))
    assert as_bytes(_call(harness, app, "loadBytesFrom(uint64,uint64)", 0, SLOT, before=[empty])[0]) == b""
    harness.call(app, "loadBytesFrom(uint64,uint64)", 0, SLOT, expect_revert=Trap("can't use gloadss on self"))


# ─── Crypto.vrfVerify ──────────────────────────────────────────────────────

# ECVRF-ED25519-SHA512-Elligator2 (draft-irtf-cfrg-vrf-03, the suite of `vrf_verify VrfAlgorand`), its first two
# test vectors: public key, message, proof and the output of the proof.
VRF_VECTORS = (
    ("d75a980182b10ab7d54bfed3c964073a0ee172f3daa62325af021a68f707511a", "",
     "b6b4699f87d56126c9117a7da55bd0085246f4c56dbc95d20172612e9d38e8d7ca65e573a126ed88d4e30a46f80a666854d675cf3b"
     "a81de0de043c3774f061560f55edc256a787afe701677c0f602900",
     "5b49b554d05c0cd5a5325376b3387de59d924fd1e13ded44648ab33c21349a603f25b84ec5ed887995b33da5e3bfcb87cd2f64521c"
     "4c62cf825cffabbe5d31cc"),
    ("3d4017c3e843895a92b70aa74d1b7ebc9c982ccf2ec4968cc0cd55f12af4660c", "72",
     "ae5b66bdf04b4c010bfe32b2fc126ead2107b697634f6f7337b9bff8785ee111200095ece87dde4dbe87343f6df3b107d91798c8a7"
     "eb1245d3bb9c5aafb093358c13e6ae1111a55717e895fd15f99f07",
     "94f4487e1b2fec954309ef1289ecb2e15043a2461ecc7b2ae7d4470607ef82eb1cfa97d84991fe4a7bfdfd715606bc27e2967a6c55"
     "7cfb5875879b671740b7d8"),
)
VRF = "verify(bytes,bytes,bytes)"


def _vrf(harness, app, message, proof, public_key, **options):
    # vrf_verify costs 5,700 opcodes: the call needs a pooled budget.
    return harness.call(app, VRF, message, proof, public_key, budget_pool=12, extra_fee=20_000, **options)


@pytest.mark.parametrize("public_key, message, proof, output", VRF_VECTORS,
                         ids=["empty-message", "one-byte-message"])
def test_crypto_vrf_verify_accepts_the_test_vectors(harness, public_key, message, proof, output):
    """Crypto.vrfVerify returns the 64-byte output of a valid proof and true."""
    app = harness.compile_and_deploy(CONTRACTS / "vrf_verify.sol")
    returned, valid = _vrf(harness, app, *(bytes.fromhex(part) for part in (message, proof, public_key))).abi_return
    assert valid is True
    assert as_bytes(returned) == bytes.fromhex(output)


def test_crypto_vrf_verify_rejects_a_proof_of_another_message(harness):
    """A proof that does not verify gives false and 64 zero bytes; a proof that is not 80 bytes, or a key that is
    not 32, fails the program (the opcode takes fixed sizes)."""
    app = harness.compile_and_deploy(CONTRACTS / "vrf_verify.sol")
    public_key, _, proof, _ = (bytes.fromhex(part) for part in VRF_VECTORS[0])
    returned, valid = _vrf(harness, app, b"another message", proof, public_key).abi_return
    assert valid is False
    assert as_bytes(returned) == bytes(64)
    for bad_proof, bad_key, reason in ((proof[:79], public_key, Trap("vrf proof wrong size")),
                                       (proof, public_key[:31], Trap("vrf pubkey wrong size"))):
        _vrf(harness, app, b"", bad_proof, bad_key, expect_revert=reason)


# ─── IntMath: integer square roots ─────────────────────────────────────────

SQRT_INPUTS = [0, 1, 2, 3, 4, 15, 16, 17, 10**18, 2 * 10**46, 2**128 - 1, 2**128, 2**255, 2**256 - 1]


def test_int_math_sqrt(harness):
    """IntMath.sqrt(x) is the largest r with r * r <= x, over the whole uint256 range (AVM bsqrt)."""
    app = harness.compile_and_deploy(CONTRACTS / "int_math.sol")
    for x in SQRT_INPUTS:
        assert as_int(harness.call(app, "sqrt(uint256)", x).abi_return) == math.isqrt(x), x


def test_int_math_sqrt64(harness):
    """IntMath.sqrt64(x) is the largest r with r * r <= x, over the whole uint64 range (AVM sqrt)."""
    app = harness.compile_and_deploy(CONTRACTS / "int_math.sol")
    for x in [0, 1, 2, 3, 4, 15, 16, 17, 10**18, 2**63, 2**64 - 1]:
        assert as_int(harness.call(app, "sqrt64(uint64)", x).abi_return) == math.isqrt(x), x


def test_int_math_sqrt_of_a_narrower_argument(harness):
    """A uint128 argument widens to IntMath.sqrt's uint256 parameter."""
    app = harness.compile_and_deploy(CONTRACTS / "int_math.sol")
    for x in [0, 17, 2**128 - 1]:
        assert as_int(harness.call(app, "sqrt128(uint128)", x).abi_return) == math.isqrt(x), x
