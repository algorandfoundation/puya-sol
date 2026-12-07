"""Constructors with more than 15 parameters (ARC-4 router packing).

The ARC-4 router reads parameters 15 and on of `__postInit` as one tuple in the
last application argument; `new C(...)` must send them so. Expected hashes are
solc 0.8.34 via-IR (optimizer) on py-evm, for both direct and `new` deployment.
"""
import pytest
from framework.dual import invoke

SOURCE = "puyasolRegression/contracts/ctor_many_params.sol"
H16 = bytes.fromhex("4b36a9a342c5d9f65cbd23135803ddbd96eb49ac77e8001ca1bb36ade159a4b4")
H20 = bytes.fromhex("b4a17d27b0a7fe24bc10f027bf2142a6760c7e4dc981d476d3f98b480905edc2")
A16 = [1, 2, True, bytes.fromhex("0a0b"), 4, "five", 6, 7, (8).to_bytes(32, "big"), 9, False, 11,
       bytes.fromhex("0c0d0e"), 13, True, 15]
A20 = A16 + ["sixteen", True, 18, bytes.fromhex("13")]


@pytest.mark.parametrize("profile", ["arc4", "evm"])
def test_new_with_many_constructor_parameters(harness, profile):
    artifacts = harness.compile(SOURCE, extra_args=["--contract-abi", profile])
    maker = harness.deploy(artifacts, "WideMaker", fund_wei=20_000_000)
    assert invoke(harness, maker, profile, "make16()", (), ("bytes32",))[0] == H16
    assert invoke(harness, maker, profile, "make20()", (), ("bytes32",))[0] == H20


def test_direct_deploy_with_many_constructor_parameters(harness):
    artifacts = harness.compile(SOURCE)
    for name, args, expected in (("Wide16", A16, H16), ("Wide20", A20, H20)):
        app = harness.deploy(artifacts, name, ctor_args=list(args))
        assert invoke(harness, app, "arc4", "h()", (), ("bytes32",))[0] == expected
