"""Nothing runs before a deferred constructor.

The create transaction only marks the constructor pending; `__postInit` runs
it later. Until then the router admits only the creator-gated construction
routes, so no one (the creator included) can call into unconstructed state —
e.g. take ownership of a contract whose constructor locks its initializer.
Construction ends only by running the constructor, as on EVM. A deployment that
installs the program without its creation call (an implementation behind a
proxy, whose constructor ran in its own account) finds it already finished.
"""
import json
import os
import re

import pytest
from algosdk.abi import Method
from algosdk.account import generate_account
from algosdk.atomic_transaction_composer import (
    AtomicTransactionComposer,
    EmptySigner,
    TransactionWithSigner,
)
from algosdk.encoding import decode_address
from algosdk.transaction import ApplicationCallTxn, OnComplete, PaymentTxn, wait_for_confirmation
from algosdk.v2client.models import SimulateRequest
from eth_abi import encode
from framework.values import evm_selector as _evm_selector

SOURCE = "puyasolRegression/contracts/constructor_pending.sol"
PROFILES = ["arc4", "evm"]
PENDING = "constructor has not run"
FINISHED = "constructor already finished"
CREATOR_ONLY = "only the app creator can finish the constructor"


class Gate:
    def __init__(self, harness, profile, **deploy):
        artifacts = harness.compile(SOURCE, extra_args=["--contract-abi", profile])
        self.harness, self.profile = harness, profile
        self.app = harness.deploy(artifacts, "Gate", **(deploy or {"defer_postinit": True}))
        spec = json.loads(artifacts.by_contract["Gate"]["arc56"].read_text())
        self.errors = {pc: entry["errorMessage"]
                       for entry in spec["sourceInfo"]["approval"]["sourceInfo"]
                       for pc in entry["pc"]}

    def args(self, signature, *addresses, returns="void"):
        """ApplicationArgs of a Solidity call taking addresses."""
        if self.profile == "arc4":
            return [Method.from_signature(signature + returns).get_selector(),
                    *(decode_address(a) for a in addresses)]
        words = [_address_word(a) for a in addresses]
        return [_evm_selector(signature), encode(["bytes32"] * len(words), words)]

    def error(self, sender, app_args):
        """Simulate one NoOp call; None when accepted, else the failing assert's message."""
        algod = self.harness.localnet.algod
        atc = AtomicTransactionComposer()
        atc.add_transaction(TransactionWithSigner(ApplicationCallTxn(
            sender, algod.suggested_params(), self.app.app_id, OnComplete.NoOpOC,
            app_args=app_args, note=os.urandom(8)), EmptySigner()))
        failure = atc.simulate(algod, SimulateRequest(
            txn_groups=[], allow_empty_signatures=True, allow_unnamed_resources=True,
            extra_opcode_budget=20_000)).failure_message
        if not failure:
            return None
        pc = re.search(r"pc=(\d+)", failure)
        assert pc and int(pc.group(1)) in self.errors, failure
        return self.errors[int(pc.group(1))]

    def word(self, signature, returns):
        """A getter's 32-byte result."""
        if self.profile == "evm":
            result = self.harness.call_raw(self.app, _evm_selector(signature), extra_args=(b"",))
            return next(log[4:] for log in reversed(result.logs)
                        if log.startswith(bytes.fromhex("151f7c75")))
        value = self.harness.call(self.app, signature).abi_return
        return decode_address(value) if returns == "address" else value.to_bytes(32, "big")


def _address_word(address):
    return bytes(12) + decode_address(address)[12:]


def _lifecycle(name, profile="arc4"):
    """The lifecycle route's selector: ARC-4 method selector, or the EVM profile's keccak selector."""
    if profile == "evm":
        return [_evm_selector(name + "()")]
    return [Method.from_signature(name + "()void").get_selector()]


def _stranger(harness):
    """A funded account that is not the creator."""
    address = generate_account()[1]
    algod = harness.localnet.algod
    funding = PaymentTxn(harness.localnet.account.address, algod.suggested_params(),
                         address, 1_000_000, note=os.urandom(8))
    wait_for_confirmation(algod, algod.send_transaction(
        funding.sign(harness.localnet.account.private_key)), 4)
    return address


@pytest.mark.one_program("the routes that wait for the constructor")
@pytest.mark.parametrize("profile", PROFILES)
def test_nothing_runs_before_the_constructor(harness, profile):
    gate = Gate(harness, profile)
    creator, stranger = harness.localnet.account.address, _stranger(harness)
    for sender in (stranger, creator):
        assert gate.error(sender, gate.args("initialize(address)", sender)) == PENDING
        assert gate.error(sender, gate.args("owner()", returns="address")) == PENDING
        assert gate.error(sender, []) == PENDING
    assert gate.error(stranger, _lifecycle("__postInit", profile)) == CREATOR_ONLY

    if profile == "evm":
        harness.call_raw(gate.app, _evm_selector("__postInit()"))
    else:
        harness.call(gate.app, "__postInit()")
    # The constructor locked the initializer, as on EVM.
    assert gate.error(stranger, gate.args("initialize(address)", stranger)) == "locked"
    assert gate.word("owner()", "address") == bytes(32)
    assert gate.error(stranger, []) is None
    harness.call_bare(gate.app)
    assert int.from_bytes(gate.word("hits()", "uint256"), "big") == 1
    assert gate.error(creator, _lifecycle("__postInit", profile)) == FINISHED


@pytest.mark.one_program("reads the errors of the program it installs from that program's ARC-56")
@pytest.mark.parametrize("profile", PROFILES)
def test_a_program_installed_without_its_constructor_is_finished(harness, profile):
    gate = Gate(harness, profile, skip_postinit=True)
    creator, stranger = harness.localnet.account.address, _stranger(harness)
    # The initializer is open: the constructor never ran.
    assert gate.error(stranger, gate.args("initialize(address)", stranger)) is None
    selector, *rest = gate.args("initialize(address)", creator)
    harness.call_raw(gate.app, selector, extra_args=tuple(rest))
    owner = decode_address(creator) if profile == "arc4" else _address_word(creator)
    assert gate.word("owner()", "address") == owner
    assert gate.error(stranger, gate.args("initialize(address)", stranger)) == "locked"
    assert gate.error(creator, _lifecycle("__postInit", profile)) == FINISHED
