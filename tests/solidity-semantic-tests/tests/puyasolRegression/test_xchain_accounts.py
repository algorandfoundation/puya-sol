"""xchain account model (--xchain-template) — docs/src/content/docs/evm/.

A 20-byte EVM identity E owns the LogicSig account A(E) =
sha512_256("Program" || template-with-owner-spliced). This lane proves the
whole loop with a TOY approve-all template compiled on the spot:

- payout to a 160-bit identity funds A(E) — and A(E) is genuinely
  SPENDABLE: the lsig signs a payment out again;
- an app call SENT BY A(E) carrying the owner claim (its note: "xchain:b" ++ E) adopts E as
  msg.sender (whoami == E; deposit keys on E);
- a false claim from the wrong sender is rejected by the entry arm.
"""

import base64
import hashlib

import pytest
from algosdk import transaction
from algosdk.atomic_transaction_composer import (
    AtomicTransactionComposer, LogicSigTransactionSigner, TransactionWithSigner)
from algosdk.encoding import encode_address
from eth_abi import encode as evm_abi_encode

from framework.compile import CompileError
from framework.call import _populate_group_resources_progressively
from framework.values import evm_selector as sel
from framework.xchain import CLAIM_PREFIX
from framework.revert import Check

PLACEHOLDER = bytes.fromhex("ee" * 20)
OWNER = __import__("os").urandom(20)  # fresh per run: A(E) is deterministic

# Version 12: the node's v13+ check rejects LogicSigs whose hash is an Ed25519
# point, and a fixed template cannot keep every owner's program off the curve.
TOY_TEMPLATE_TEAL = f"""#pragma version 12
pushbytes 0x{PLACEHOLDER.hex()}
pop
pushint 1
"""


def template_for_owner(algod, owner):
    """The pinned test template (the same bytes serve every owner)."""
    program = base64.b64decode(algod.compile(TOY_TEMPLATE_TEAL)["result"])
    assert program[0] == 12 and program.count(PLACEHOLDER) == 1
    return program


def lsig_address(program: bytes) -> str:
    return encode_address(hashlib.new(
        "sha512_256", b"Program" + program).digest())


def evm_ret(result):
    magic = bytes.fromhex("151f7c75")
    return next((bytes(l)[4:] for l in reversed(result.logs)
                 if bytes(l).startswith(magic)), None)


def test_xchain_accounts(harness):
    """puyasolRegression/contracts/xchain_accounts.sol"""
    client = harness.localnet.algod
    acct = harness.localnet.account

    template = template_for_owner(client, OWNER)
    assert template.count(PLACEHOLDER) == 1

    arts = harness.compile(
        "puyasolRegression/contracts/xchain_accounts.sol",
        extra_args=["--contract-abi", "evm",
                    "--xchain-template", template.hex(),
                    "--xchain-placeholder", PLACEHOLDER.hex()])
    app = harness.deploy(arts, extra_funding_microalgos=2_000_000)

    owner_prog = template.replace(PLACEHOLDER, OWNER)
    derived = lsig_address(owner_prog)

    # 1. payout(E) funds A(E) — the derived, spendable account.
    amount = 250_000
    body = evm_abi_encode(["address", "uint256"],
                          ["0x" + OWNER.hex(), amount])
    r = harness.call_raw(app, sel("payout(address,uint256)"),
                         extra_args=(body,), extra_fee=10_000)
    assert client.account_info(derived)["amount"] == amount

    # 2. A(E) SPENDS: the lsig signs a payment back out.
    lsig = transaction.LogicSigAccount(owner_prog)
    sp = client.suggested_params()
    pay = transaction.PaymentTxn(derived, sp, acct.address, 50_000)
    txid = client.send_transaction(
        transaction.LogicSigTransaction(pay, lsig))
    transaction.wait_for_confirmation(client, txid, 4)
    assert client.account_info(derived)["amount"] < amount

    # 3. A(E) calls the app WITH the owner claim: msg.sender adopts E.
    def lsig_app_call(selector, bodybytes, claim=OWNER):
        atc = AtomicTransactionComposer()
        sp2 = client.suggested_params()
        sp2.flat_fee = True
        sp2.fee = 2000
        txn = transaction.ApplicationNoOpTxn(
            derived, sp2, app.app_id, app_args=[selector, bodybytes],
            note=CLAIM_PREFIX + claim if claim is not None else None)
        atc.add_transaction(
            TransactionWithSigner(txn, LogicSigTransactionSigner(lsig)))
        atc = _populate_group_resources_progressively(atc, client, "xchain")
        return atc.execute(client, 4)

    res = lsig_app_call(sel("whoami()"), b"")
    logs = [base64.b64decode(l) for l in
            client.pending_transaction_info(res.tx_ids[0]).get("logs", [])]
    ret = next(l[4:] for l in reversed(logs)
               if l.startswith(bytes.fromhex("151f7c75")))
    assert ret[-20:] == OWNER

    # deposit keys on the TRUE identity E.
    lsig_app_call(sel("deposit(uint256)"),
                  evm_abi_encode(["uint256"], [77]))
    balbody = evm_abi_encode(["address"], ["0x" + OWNER.hex()])
    r = harness.call_raw(app, sel("bal(address)"), extra_args=(balbody,))
    assert int.from_bytes(evm_ret(r), "big") == 77

    # 4. a FALSE claim (wrong sender for the claimed owner) is rejected.
    import pytest
    other = bytes.fromhex("99" * 20)
    with pytest.raises(Exception, match="logic eval error: assert failed"):
        lsig_app_call(sel("whoami()"), b"", claim=other)


def test_xchain_reads_name_the_account_payments_reach(harness):
    """puyasolRegression/contracts/xchain_account_reads.sol

    An address names one account: the balance, minimum balance and asset reads of a 160-bit identity E read A(E),
    the account payments and asset transfers to E reach."""
    client = harness.localnet.algod
    template = template_for_owner(client, OWNER)
    arts = harness.compile(
        "puyasolRegression/contracts/xchain_account_reads.sol",
        extra_args=["--contract-abi", "evm", "--allow-divergence", "address-balance-units",
                    "--xchain-template", template.hex(), "--xchain-placeholder", PLACEHOLDER.hex()])
    app = harness.deploy(arts, extra_funding_microalgos=2_000_000)
    owner_prog = template.replace(PLACEHOLDER, OWNER)
    derived = lsig_address(owner_prog)
    who = evm_abi_encode(["address"], ["0x" + OWNER.hex()])

    harness.call_raw(app, sel("payout(address,uint256)"),
                     extra_args=(evm_abi_encode(["address", "uint256"], ["0x" + OWNER.hex(), 250_000]),),
                     extra_fee=10_000)
    info = client.account_info(derived)
    for signature in ("nativeBalance(address)", "yulBalance(address)", "avmBalance(address)"):
        r = harness.call_raw(app, sel(signature), extra_args=(who,))
        assert int.from_bytes(evm_ret(r), "big") == info["amount"], signature
    r = harness.call_raw(app, sel("avmMinBalance(address)"), extra_args=(who,))
    assert int.from_bytes(evm_ret(r), "big") == info["min-balance"]

    # A(E) opts in to the contract's asset; a transfer to E lands there, and E's asset balance reads it.
    asset = int.from_bytes(evm_ret(harness.call_raw(app, sel("create()"), extra_args=(b"",), extra_fee=10_000)),
                           "big")
    lsig = transaction.LogicSigAccount(owner_prog)
    optin = transaction.AssetTransferTxn(derived, client.suggested_params(), derived, 0, asset)
    transaction.wait_for_confirmation(client, client.send_transaction(transaction.LogicSigTransaction(optin, lsig)), 4)
    harness.call_raw(app, sel("sendAsset(address,uint64)"),
                     extra_args=(evm_abi_encode(["address", "uint64"], ["0x" + OWNER.hex(), 7]),), extra_fee=10_000)
    assert client.account_asset_info(derived, asset)["asset-holding"]["amount"] == 7
    r = harness.call_raw(app, sel("assetBalance(address)"), extra_args=(who,))
    assert int.from_bytes(evm_ret(r), "big") == 7


def test_xchain_library_msg_sender(harness):
    """puyasolRegression/contracts/xchain_library_sender.sol

    A library that reads msg.sender under the xchain profile must inline the
    claim check: root subroutines cannot call the memoized __evm_sender
    instance method (puya: "invocation of instance method outside of a
    contract method" — the Permit2 chainwide regression). Library and
    contract-method readers must agree on the sender.
    """
    client = harness.localnet.algod
    acct = harness.localnet.account
    template = template_for_owner(client, OWNER)
    arts = harness.compile(
        "puyasolRegression/contracts/xchain_library_sender.sol",
        extra_args=["--contract-abi", "evm",
                    "--xchain-template", template.hex(),
                    "--xchain-placeholder", PLACEHOLDER.hex()])
    app = harness.deploy(arts, "LibSender")

    # No claim presented: an Algorand account has no msg.sender, and the library's read reverts as the contract's.
    harness.call_raw(app, sel("libSender()"), extra_args=(b"",), extra_fee=10_000, expect_revert=Check('msg.sender: the caller is an Algorand account with no 160-bit identity; call through its xchain account with the owner claim in the note'))

    owner_prog = template.replace(PLACEHOLDER, OWNER)
    lsig = transaction.LogicSigAccount(owner_prog)
    fund = transaction.PaymentTxn(acct.address, client.suggested_params(), lsig_address(owner_prog), 1_000_000)
    transaction.wait_for_confirmation(client, client.send_transaction(fund.sign(acct.private_key)), 4)

    def claimed_call(selector, body):
        params = client.suggested_params()
        params.flat_fee, params.fee = True, 12_000
        txn = transaction.ApplicationNoOpTxn(lsig_address(owner_prog), params, app.app_id,
                                             app_args=[selector, body], note=CLAIM_PREFIX + OWNER)
        atc = AtomicTransactionComposer()
        atc.add_transaction(TransactionWithSigner(txn, LogicSigTransactionSigner(lsig)))
        atc = _populate_group_resources_progressively(atc, client, "xchain")
        result = atc.execute(client, 4)
        logs = [base64.b64decode(log) for log in client.pending_transaction_info(result.tx_ids[0]).get("logs", [])]
        return next(log[4:] for log in reversed(logs) if log.startswith(bytes.fromhex("151f7c75")))

    assert claimed_call(sel("libSender()"), b"")[-20:] == OWNER
    body = evm_abi_encode(["uint256"], [7])
    assert claimed_call(sel("libTag(uint256)"), body) == claimed_call(sel("ownTag(uint256)"), body)


def test_version_13_template_is_refused(harness):
    """From version 13 the node rejects on-curve LogicSig hashes (about half of all owners)."""
    template = bytes([13, 0x80, 20]) + PLACEHOLDER + bytes([0x48, 0x81, 0x01])
    with pytest.raises(CompileError, match="assemble the LogicSig template as version 12 or lower"):
        harness.compile("puyasolRegression/contracts/xchain_accounts.sol",
                        extra_args=["--contract-abi", "evm", "--xchain-template", template.hex(),
                                    "--xchain-placeholder", PLACEHOLDER.hex()])
