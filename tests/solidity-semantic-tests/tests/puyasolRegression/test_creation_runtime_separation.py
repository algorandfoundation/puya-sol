"""A contract with a deferred constructor deployed through its creation program (--creation-runtime-separation).

The option builds such a contract as two programs: `<C>` answers creation and the deferred-constructor routes
only, and `<C>__runtime` has every other route and no constructor. The application is created with the first; the
`__postInit` call must be an UpdateApplication that carries the second, so the call that runs the constructor
installs the program the application runs from then on. The constructor writes an immutable, plain state, a
mapping entry, a dynamic array and an internal function pointer, and the runtime program reads them back.
Expected values are solc 0.8.38's on py-evm for the same constructor arguments, the same with both generators.
"""
import base64
import json

import pytest
from algosdk import transaction
from algosdk.abi import Method

from framework.dual import dual_call
from framework.revert import Check, RawRevert

SOURCE = "puyasolRegression/contracts/creation_runtime_separation.sol"
TRANSIENT = "puyasolRegression/contracts/creation_runtime_separation_transient.sol"


def build(harness, via_ir, profile, *extra):
    return harness.compile(SOURCE, via_yul_behavior=via_ir, extra_args=["--contract-abi", profile, *extra])


def approval_size(artifacts, name="Vault", runtime=False):
    path = artifacts.by_contract[name]["approval_teal"]
    if runtime:
        path = path.with_name(path.name.replace(".approval.teal", "__runtime.approval.teal"))
    return path.with_suffix(".bin").stat().st_size


def test_constructor_call_installs_the_runtime_program(harness, via_ir, profile):
    artifacts = build(harness, via_ir, profile, "--creation-runtime-separation")
    app = harness.deploy(artifacts, "Vault", ctor_args=[1000, 7], creation_runtime_separation=True, fund_wei=2_000_000)
    assert dual_call(harness, app, profile, "cap()") == (1000,)
    assert dual_call(harness, app, profile, "history(uint256)", (0,)) == (7,)
    assert dual_call(harness, app, profile, "history(uint256)", (1,)) == (1000,)
    assert dual_call(harness, app, profile, "read()") == (2000,)
    assert dual_call(harness, app, profile, "historyLength()") == (2,)
    assert dual_call(harness, app, profile, "ownerIsSender()", returns=("bool",)) == (True,)
    assert dual_call(harness, app, profile, "deposit(uint256)", (5,)) == (12,)
    assert dual_call(harness, app, profile, "historyLength()") == (3,)
    assert dual_call(harness, app, profile, "history(uint256)", (2,)) == (5,)


def test_creation_program_has_only_the_constructor_routes(harness, via_ir, profile):
    artifacts = build(harness, via_ir, profile, "--creation-runtime-separation")
    app = harness.deploy(artifacts, "Vault", ctor_args=[1000, 7], creation_runtime_separation=True, defer_postinit=True)
    if profile == "evm":
        dual_call(harness, app, profile, "cap()", reverts=Check('creation is a NoOp call, initialization an UpdateApplication call'))
        dual_call(harness, app, profile, "deposit(uint256)", (5,), reverts=Check('creation is a NoOp call, initialization an UpdateApplication call'))
    else:
        # The creation program's interface does not list them: by their ARC-4 selectors.
        harness.call_raw(app, Method.from_signature("cap()uint256").get_selector(), expect_revert=RawRevert(b""))
        harness.call_raw(app, Method.from_signature("deposit(uint256)uint256").get_selector(),
                         extra_args=((5).to_bytes(32, "big"),), expect_revert=RawRevert(b""))


def test_constructor_cannot_finish_as_a_plain_call(harness, via_ir, profile):
    """__postInit sent as a NoOp call would leave the creation program in place: it is refused."""
    artifacts = build(harness, via_ir, profile, "--creation-runtime-separation")
    app = harness.deploy(artifacts, "Vault", ctor_args=[1000, 7], creation_runtime_separation=True, defer_postinit=True)
    dual_call(harness, app, profile, "__postInit(uint256,uint256)", (1000, 7),
              reverts=RawRevert(b"") if profile == "arc4"
              else Check("creation is a NoOp call, initialization an UpdateApplication call"))


def test_runtime_program_refuses_an_update(harness, via_ir, profile):
    """Once installed, the runtime program takes NoOp calls only: no sender can replace it."""
    artifacts = build(harness, via_ir, profile, "--creation-runtime-separation")
    app = harness.deploy(artifacts, "Vault", ctor_args=[1000, 7], creation_runtime_separation=True, fund_wei=2_000_000)
    client, account = harness.localnet.algod, harness.localnet.account
    entry = artifacts.by_contract["Vault"]
    programs = [base64.b64decode(client.compile(entry[key].read_text())["result"])
                for key in ("approval_teal", "clear_teal")]
    update = transaction.ApplicationUpdateTxn(account.address, client.suggested_params(), app.app_id, *programs)
    with pytest.raises(Exception, match="logic eval error|rejected by ApprovalProgram|assert failed|err opcode"):
        transaction.wait_for_confirmation(client, client.send_transaction(update.sign(account.private_key)), 4)
    assert dual_call(harness, app, profile, "cap()") == (1000,)


@pytest.mark.one_program("compares a compile without the option")
def test_outputs_state_the_call_that_runs_the_constructor(harness, via_ir, profile):
    """A deployment tool reads the kind of call from the outputs: the ARC-56 under the ARC-4 profile, the lifecycle
    routes of the manifest under the EVM profile, where the ARC-56 has no methods."""
    for flags, completion in (((), "NoOp"), (("--creation-runtime-separation",), "UpdateApplication")):
        entry = build(harness, via_ir, profile, *flags).by_contract["Vault"]
        if profile == "evm":
            manifest = json.loads((entry["arc56"].parent / "artifact-manifest.json").read_text())
            stated = {name: route["completion"] for name, route in manifest["lifecycle"]["Vault"].items()}
        else:
            methods = json.loads(entry["arc56"].read_text())["methods"]
            stated = {m["name"]: m["actions"]["call"] for m in methods if m["name"].startswith("__")}
            completion = [completion]
        assert stated == {"__postInit": completion}


def test_pair_is_deployed_without_being_told(harness, via_ir, profile):
    """The harness takes the pair from what the outputs state, so a suite run with the option deploys through it."""
    app = harness.deploy(build(harness, via_ir, profile, "--creation-runtime-separation"), "Vault",
                         ctor_args=[1000, 7], fund_wei=2_000_000)
    assert dual_call(harness, app, profile, "cap()") == (1000,)
    assert dual_call(harness, app, profile, "deposit(uint256)", (5,)) == (12,)


@pytest.mark.parametrize("flags", [[], ["--creation-runtime-separation"]], ids=["one-program", "pair"])
def test_transient_storage_is_gone_in_the_next_transaction(harness, via_ir, profile, flags):
    """What a call leaves in transient storage is cleared when it ends, also when the application runs its runtime
    program: the next transaction reads zero and can enter again."""
    artifacts = harness.compile(TRANSIENT, via_yul_behavior=via_ir, extra_args=["--contract-abi", profile, *flags])
    app = harness.deploy(artifacts, "TransientLedger", ctor_args=[100], fund_wei=2_000_000)
    for amount, total in ((5, 105), (7, 112)):
        added = dual_call(harness, app, profile, "add(uint128)", (amount,), returns=("uint128", "bool", "uint256"))
        assert added == (amount, True, total)
        assert dual_call(harness, app, profile, "pending()", returns=("uint128",)) == (0,)
        assert dual_call(harness, app, profile, "total()") == (total,)


def test_runtime_program_of_more_than_four_pages_is_installed(harness):
    """The installing call carries the runtime program: one over 8,192 bytes, as the creation call carries it."""
    source = "puyasolRegression/contracts/evm/creation_runtime_separation_large.sol"
    flags = ["--contract-abi", "evm"]
    one = harness.deploy(harness.compile(source, via_yul_behavior=True, extra_args=flags), "LargeRuntime",
                         ctor_args=[77])
    artifacts = harness.compile(source, via_yul_behavior=True, extra_args=[*flags, "--creation-runtime-separation"])
    assert approval_size(artifacts, "LargeRuntime", runtime=True) > 8192
    two = harness.deploy(artifacts, "LargeRuntime", ctor_args=[77], creation_runtime_separation=True)
    for app in (one, two):
        assert dual_call(harness, app, "evm", "tag()") == (77,)
    call = ("s2(uint8,string)", (7, "seven"), ("bytes",))
    assert dual_call(harness, two, "evm", *call) == dual_call(harness, one, "evm", *call)


@pytest.mark.one_program("compares a compile without the option")
def test_each_program_is_smaller_than_the_one_program(harness, via_ir, profile):
    one = approval_size(build(harness, via_ir, profile))
    two = build(harness, via_ir, profile, "--creation-runtime-separation")
    assert approval_size(two) < one
    assert approval_size(two, runtime=True) < one
