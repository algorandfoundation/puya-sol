"""Source-level reproductions, with canonical solc legacy/viaIR controls."""

import base64
import os

import pytest
from algosdk import transaction
from eth_abi import encode

from framework.xchain import CLAIM_PREFIX
from framework.dual import invoke
from framework.values import keccak256
from framework.revert import Check, Trap

SOURCE = "puyasolRegression/contracts/source_correctness.sol"


@pytest.mark.parametrize("via_ir", [False, True], ids=["legacy", "via-ir"])
def test_self_overload_identity(harness, via_ir):
    app = harness.compile_and_deploy("puyasolRegression/contracts/self_overloads.sol",
        "SelfOverloads", via_yul_behavior=via_ir, extra_args=["--contract-abi", "evm"])
    for method in ("signatureCall", "selectorCall", "typedCall"):
        assert invoke(harness, app, "evm", method + "()") == (32,)
    # missingOverload(): EVM returns ok == false; a failed self-call copy
    # aborts the AVM transaction instead.


@pytest.mark.parametrize("via_ir", [False, True], ids=["legacy", "via-ir"])
@pytest.mark.parametrize("profile", ["arc4", "evm"])
def test_inline_array_calls(harness, via_ir, profile):
    artifacts = harness.compile(SOURCE, via_yul_behavior=via_ir, extra_args=["--contract-abi", profile])
    app = harness.deploy(artifacts, "InlineArrayCalls", fund_wei=5_000_000)
    target = harness.deploy(artifacts, "CallTarget", fund_wei=5_000_000)
    assert invoke(harness, app, profile, "selfArray()") == (7,)
    assert invoke(harness, app, profile, "forwardedArray(address)", [target.app_id.to_bytes(32, "big")]) == (7,)
    assert invoke(harness, app, profile, "encodedArray()", returns=["bytes"]) == (
        keccak256(b"sum(uint256[2])")[:4] + encode(["uint256[2]"], [[3, 4]]),)


@pytest.mark.parametrize("via_ir", [False, True], ids=["legacy", "via-ir"])
@pytest.mark.parametrize("profile", ["arc4", "evm"])
def test_signed_mapping_getters(harness, via_ir, profile):
    app = harness.compile_and_deploy(SOURCE, "SignedKeys", via_yul_behavior=via_ir,
        extra_args=["--contract-abi", profile])
    widths = [72, 128, 248, 256]
    for values in ([-1] * 4, [-(1 << (bits - 1)) for bits in widths], [(1 << (bits - 1)) - 1 for bits in widths]):
        # ARC4 carries signed wide inputs as their declared-width TC uintN.
        wire = values if profile == "evm" else [value % (1 << bits) for value, bits in zip(values, widths)]
        signature = "put(int72,int128,int248,int256,uint256)"
        if profile == "evm":
            result = harness.call_raw(app, keccak256(signature.encode())[:4],
                extra_args=[encode(["int72", "int128", "int248", "int256", "uint256"], [*wire, 77])],
                extra_fee=40_000, budget_pool=8)
        else:
            result = harness.call(app, signature, *wire, 77, extra_fee=40_000)
        for name, bits, value in zip(["small", "medium", "large", "word"], widths, wire):
            assert invoke(harness, app, profile, f"{name}(int{bits})", [value]) == (77,)
        assert invoke(harness, app, profile, "explicitGet(int128)", [wire[1]]) == (77,)
        assert invoke(harness, app, profile, "nested(int128,int72)", [wire[1], wire[0]]) == (77,)


@pytest.mark.parametrize("via_ir", [False, True], ids=["legacy", "via-ir"])
@pytest.mark.parametrize("profile", ["arc4", "evm"])
def test_hash_memory_ranges(harness, via_ir, profile):
    app = harness.compile_and_deploy(SOURCE, "HashRanges", via_yul_behavior=via_ir,
                                    extra_args=["--contract-abi", profile])
    memory = bytearray(20480)
    memory[4080:4112] = (0x1234).to_bytes(32, "big")
    for offset in (4079, 4080, 4095, 4096):
        for length in (0, 1, 31, 32, 33):
            expected = keccak256(bytes(memory[offset:offset + length]))
            assert invoke(harness, app, profile, "dynamicHash(uint256,uint256)", [offset, length], ["bytes32"]) == (expected,)
        assert invoke(harness, app, profile, "fixedHash(uint256)", [offset], ["bytes32"]) == (
            keccak256(bytes(memory[offset:offset + 32])),)
    for offset in (0, 2**64, 2**256 - 1):
        assert invoke(harness, app, profile, "dynamicHash(uint256,uint256)", [offset, 0], ["bytes32"]) == (
            keccak256(b""),)
        assert invoke(harness, app, profile, "emptyHash(uint256)", [offset], ["bytes32"]) == (keccak256(b""),)
    assert invoke(harness, app, profile, "tailHash(uint256)", [1], ["bytes32"]) == (keccak256(b"\xab"),)
    assert invoke(harness, app, profile, "fixedTailHash()", returns=["bytes32"]) == (keccak256(b"\xab"),)
    invoke(harness, app, profile, "tailHash(uint256)", [2], ["bytes32"], reverts=Trap('invalid scratch index 256'))


@pytest.mark.parametrize("via_ir", [False, True], ids=["legacy", "via-ir"])
@pytest.mark.parametrize("xchain", [False, True])
def test_caller_identity(harness, via_ir, xchain):
    from test_xchain_accounts import PLACEHOLDER, template_for_owner

    algod, account = harness.localnet.algod, harness.localnet.account
    flags = ["--contract-abi", "evm"]
    if xchain:
        owner = os.urandom(20)
        template = template_for_owner(algod, owner)
        flags += ["--xchain-template", template.hex()]
    app = harness.compile_and_deploy(SOURCE, "CallerIdentity", via_yul_behavior=via_ir, extra_args=flags)
    methods = ["high()", "low()", "libraryLow()"]
    for method in methods:
        if xchain:
            # The harness sends from the LocalNet's Algorand account (the build names its own template), which has
            # no msg.sender: the read reverts rather than taking the account's low 20 bytes.
            harness.call_raw(app, keccak256(method.encode())[:4], extra_args=[b""], extra_fee=10_000,
                             expect_revert=Check('msg.sender: the caller is an Algorand account with no 160-bit identity; call through its xchain account with the owner claim in the note'))
        else:
            result = harness.call_raw(app, keccak256(method.encode())[:4], extra_args=[b""], extra_fee=10_000)
            assert result.logs[-1][4:] == bytes(12) + harness.evm_sender
    if not xchain:
        return
    lsig = transaction.LogicSigAccount(template.replace(PLACEHOLDER, owner))
    payment = transaction.PaymentTxn(account.address, algod.suggested_params(), lsig.address(), 500_000, note=os.urandom(8))
    transaction.wait_for_confirmation(algod, algod.send_transaction(payment.sign(account.private_key)), 4)
    for method in methods:
        tx = transaction.ApplicationNoOpTxn(lsig.address(), algod.suggested_params(), app.app_id,
            app_args=[keccak256(method.encode())[:4], b""], note=CLAIM_PREFIX + owner + os.urandom(8))
        pending = transaction.wait_for_confirmation(algod, algod.send_transaction(transaction.LogicSigTransaction(tx, lsig)), 4)
        assert base64.b64decode(pending["logs"][-1])[4:] == bytes(12) + owner
    # The same claim from the LocalNet's account, which is not A(owner), fails the call.
    false_claim = transaction.ApplicationNoOpTxn(account.address, algod.suggested_params(), app.app_id,
        app_args=[keccak256(b"low()")[:4], b""], note=CLAIM_PREFIX + owner + os.urandom(8))
    with pytest.raises(Exception, match="logic eval error"):
        transaction.wait_for_confirmation(algod, algod.send_transaction(false_claim.sign(account.private_key)), 4)
