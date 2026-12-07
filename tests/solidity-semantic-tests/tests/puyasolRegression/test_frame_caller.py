"""A re-entry frame's call-out is its app's: a delegatable app P re-entered by Q runs in a frame app, and the
frame's call to R, built with --reentrant-calls but not delegatable, must show P as msg.sender. R recognises the frame
only when P's creator is rekeyed to P (no other app can share that creator)."""

import base64
from functools import partial
from types import SimpleNamespace

from algosdk import transaction
from algosdk.logic import get_application_address

from framework.evm import app_evm_address, evm_call, setup_frames
from framework.values import evm_selector

DELEGATABLE = ["--contract-abi", "evm", "--delegatable", "--delegate-calls", "--reentrant-calls"]
PLAIN = ["--contract-abi", "evm", "--reentrant-calls"]
CONTRACT = "puyasolRegression/contracts/frame_caller.sol"


call = partial(evm_call, extra_fee=400_000, budget_pool=12)


def test_frame_call_out_is_its_apps(harness):
    delegatable = harness.compile(CONTRACT, extra_args=DELEGATABLE)
    plain = harness.compile(CONTRACT, extra_args=PLAIN)
    p = harness.deploy(delegatable, "Pinger", fund_wei=20_000_000)
    q = harness.deploy(delegatable, "Other", fund_wei=20_000_000)
    r = harness.deploy(plain, "Recorder", fund_wei=20_000_000)
    setup_frames(harness, p, q)
    # a direct call-out: P itself
    call(harness, p, "direct(address)", [app_evm_address(r.app_id)], ())
    assert call(harness, r, "last()", (), ("address",)) == (app_evm_address(p.app_id),)
    # through P's frame (P re-entered by Q): still P
    call(harness, p, "go(address,address)", [app_evm_address(q.app_id), app_evm_address(r.app_id)], ())
    assert call(harness, r, "hits()") == (2,)
    assert call(harness, r, "last()", (), ("address",)) == (app_evm_address(p.app_id),)


# Calls R (arg 2) with the selector and body (args 0, 1), naming arg 3 first in Applications.
POSER_TEAL = """#pragma version 12
txn ApplicationID
bz done
itxn_begin
pushint 6
itxn_field TypeEnum
txna ApplicationArgs 2
btoi
itxn_field ApplicationID
txna ApplicationArgs 0
itxn_field ApplicationArgs
txna ApplicationArgs 1
itxn_field ApplicationArgs
txna ApplicationArgs 3
btoi
itxn_field Applications
pushint 0
itxn_field Fee
itxn_submit
done:
pushint 1
"""


def deploy_poser(harness):
    algod, account = harness.localnet.algod, harness.localnet.account
    program = base64.b64decode(algod.compile(POSER_TEAL)["result"])
    txn = transaction.ApplicationCreateTxn(account.address, algod.suggested_params(),
        transaction.OnComplete.NoOpOC, program, program,
        transaction.StateSchema(0, 0), transaction.StateSchema(0, 0))
    app_id = transaction.wait_for_confirmation(algod, algod.send_transaction(txn.sign(account.private_key)), 4)[
        "application-index"]
    return SimpleNamespace(app_id=app_id, app_addr=get_application_address(app_id))


def test_app_sharing_a_creator_is_not_a_frame(harness):
    """An app of the same creator naming M first in Applications is itself, not M; nor does naming a nonexistent
    app fail the call."""
    plain = harness.compile(CONTRACT, extra_args=PLAIN)
    r = harness.deploy(plain, "Recorder", fund_wei=20_000_000)
    m = harness.deploy(plain, "Recorder", fund_wei=20_000_000)
    poser = deploy_poser(harness)
    for named in (m.app_id, 10**12):
        harness.call_raw(poser, evm_selector("hit()"),
                         extra_args=(b"", r.app_id.to_bytes(8, "big"), named.to_bytes(8, "big")),
                         extra_fee=40_000, budget_pool=8)
        assert call(harness, r, "last()", (), ("address",)) == (app_evm_address(poser.app_id),)
