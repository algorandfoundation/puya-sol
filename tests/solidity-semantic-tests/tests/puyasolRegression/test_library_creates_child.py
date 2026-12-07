"""A contract created inside a library function, internal and public, from the contract that calls it, with the
child's program in the creating program and with --child-programs-via-box. Results are solc 0.8.38's on py-evm,
the same under both of its code generators."""
import pytest

from framework.dual import dual_call

CALLS = (("make(uint256)", 7, 7), ("makePublic(uint256)", 9, 10), ("makeBoth(uint256)", 3, 3004))


@pytest.mark.parametrize("via_box", [False, True], ids=["embedded", "via-box"])
@pytest.mark.parametrize("profile", ["arc4", "evm"])
def test_a_library_function_creates_a_contract(harness, via_ir, profile, via_box):
    artifacts = harness.compile("puyasolRegression/contracts/library_creates_child.sol", via_yul_behavior=via_ir,
                                extra_args=["--contract-abi", profile] + (["--child-programs-via-box"] if via_box else []))
    factory = harness.deploy(artifacts, "Factory", fund_wei=20_000_000)
    got = [dual_call(harness, factory, profile, signature, (argument,), extra_fee=60_000)
           for signature, argument, _ in CALLS]
    assert got == [(expected,) for _, _, expected in CALLS]
