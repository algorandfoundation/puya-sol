"""--reentrant-calls: a call-out made by a library function of a contract with a transient state variable.

A library function is lowered once per program, outside its contract's build. Its call-out must open the
transaction's transient index before it calls out, as the same call-out written in the contract does, or the
re-entered frame's first transient write fails ("no such box 0x74"). Expected values are solc 0.8.38's on py-evm,
the same on both pipelines.
"""
from functools import partial

from framework.evm import app_evm_address, evm_call, setup_frames

FLAGS = ["--contract-abi", "evm", "--delegatable", "--delegate-calls", "--reentrant-calls"]
CALLS = (  # contract, signature, argument, result
    ("router", "goViaLibrary(uint256)", 5, 10),
    ("pool", "pendingNow()", None, 0),
    ("router", "goViaLibrary(uint256)", 7, 14),    # the frames serve a new session
    ("pool", "pendingNow()", None, 0),
    ("router", "goInPlace(uint256)", 5, 10),
    ("pool", "pendingNow()", None, 0),
    ("router", "goViaLibrary(uint256)", 1, 2),
    ("pool", "total()", None, 18),
)


def test_library_call_out_shares_transient_variables_with_the_reentered_frame(harness, via_ir):
    artifacts = harness.compile("puyasolRegression/contracts/evm/transient_variable_library_call_out.sol",
                                via_yul_behavior=via_ir, extra_args=FLAGS)
    apps = {"pool": harness.deploy(artifacts, "TransientPool", fund_wei=20_000_000),
            "router": harness.deploy(artifacts, "CallbackRouter", fund_wei=20_000_000)}
    call = partial(evm_call, extra_fee=400_000, budget_pool=12)
    setup_frames(harness, *apps.values())
    call(harness, apps["router"], "setPool(address)", [app_evm_address(apps["pool"].app_id)], ())
    for contract, signature, argument, expected in CALLS:
        arguments = [] if argument is None else [argument]
        assert call(harness, apps[contract], signature, arguments) == (expected,), (signature, argument)
