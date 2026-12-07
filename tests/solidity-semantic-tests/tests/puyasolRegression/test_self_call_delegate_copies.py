"""Self-calls through delegate copies."""

from framework import as_int

SOURCE = "puyasolRegression/contracts/self_call_delegate_copies.sol"


def test_self_call_through_uninherited_interface(harness):
    # Used to crash the compiler ("Virtual function bar not found").
    artifacts = harness.compile(SOURCE)
    app = harness.deploy(artifacts, "Facade")
    assert as_int(harness.call(app, "viaInterface()").abi_return) == 7


def test_copy_gets_the_authorities_its_callee_uses(harness):
    artifacts = harness.compile(SOURCE)
    oracle = harness.deploy(artifacts, "Oracle")
    app = harness.deploy(artifacts, "NeedsCases", ctor_args=[oracle.app_id.to_bytes(32, "big")])
    assert as_int(harness.call(app, "t1()").abi_return) == 11   # overridden modifier calls out
    assert harness.call(app, "t2()").abi_return is True         # stored internal pointer calls out
    assert as_int(harness.call(app, "t3()").abi_return) == 1    # external pointer to this


def test_parent_created_child_calls_itself(harness):
    # The child's ghost creator gets the copy's minimum balance from the child.
    artifacts = harness.compile(SOURCE)
    app = harness.deploy(artifacts, "Parent", fund_wei=5_000_000)
    assert as_int(harness.call(app, "make()", extra_fee=60_000).abi_return) == 1


def test_pointer_caller_cleans_up_its_reused_copy(harness):
    # Explicit --delegatable: a pointer call may be a self-call through a
    # reused copy, so the program declares the copy global and deletes it.
    import json
    artifacts = harness.compile(SOURCE, extra_args=["--delegatable", "--delegate-calls"])
    entry = artifacts.by_contract["PointerCaller"]
    assert "__dlg_cleanup" in entry["approval_teal"].read_text()
    spec = json.loads(entry["arc56"].read_text())
    assert "__active_selfcall" in json.dumps(spec["state"]["keys"])
