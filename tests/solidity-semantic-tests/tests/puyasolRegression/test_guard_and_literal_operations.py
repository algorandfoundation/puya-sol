"""Argument snapshots and literal conversions at shared/typed lowering boundaries."""
import pytest

from framework.dual import invoke
from framework.revert import Panic


@pytest.mark.parametrize("via_ir", [True], ids=["via-ir"])
@pytest.mark.parametrize("profile", ["arc4", "evm"])
def test_shared_guard_argument_order(harness, via_ir, profile):
    app = harness.compile_and_deploy(
        "puyasolRegression/contracts/shared_guard_arguments.sol", "SharedGuardArguments",
        via_yul_behavior=via_ir, extra_args=["--contract-abi", profile])
    for x in (0, 7, 253):
        assert invoke(harness, app, profile, "prefix(uint256)", [x]) == (x + 2,)
        assert invoke(harness, app, profile, "postfix(uint256)", [x]) == (x + 3,)
        assert invoke(harness, app, profile, "narrow(uint8)", [x]) == (x + 2,)
    for expected in (2, 4):
        assert invoke(harness, app, profile, "state()") == (expected,)
        assert invoke(harness, app, profile, "counter()") == (expected,)
    invoke(harness, app, profile, "prefix(uint256)", [(1 << 256) - 2], reverts=Panic(0x11))
    invoke(harness, app, profile, "narrow(uint8)", [254], reverts=Panic(0x11))


@pytest.mark.parametrize("via_ir", [True], ids=["via-ir"])
@pytest.mark.parametrize("profile", ["arc4", "evm"])
def test_fixed_bytes_literal_operations(harness, via_ir, profile):
    app = harness.compile_and_deploy(
        "puyasolRegression/contracts/fixed_bytes_literals.sol", "FixedBytesLiterals",
        via_yul_behavior=via_ir, extra_args=["--contract-abi", profile])
    mask = (1 << 160) - 1
    for x in (0, (1 << 256) - 1, int.from_bytes(bytes(range(32)), "big")):
        raw = x.to_bytes(32, "big")
        assert invoke(harness, app, profile, "mask(bytes32)", [raw], ["bytes32"]) == ((x & mask).to_bytes(32, "big"),)
        assert invoke(harness, app, profile, "literalLeft(bytes32)", [raw], ["bytes32"]) == (
            (x ^ (((1 << 256) - 1) ^ mask)).to_bytes(32, "big"),)
    for x in (0, 0x12345678, 0xFF000000, 0xFFFFFFFF):
        raw = x.to_bytes(4, "big")
        expected = tuple(v.to_bytes(4, "big") for v in (x & 0xFF000000, x | 0xAA000000, x ^ 0x61620000))
        assert invoke(harness, app, profile, "shortLiterals(bytes4)", [raw],
                      ["bytes4"] * 3 + ["bool"] * 2) == expected + (x == 0xFF000000, 0xFF000000 < x)
        assert invoke(harness, app, profile, "compound(bytes4)", [raw], ["bytes4"]) == (
            (((x | 0x01000000) ^ 0x02030000) & 0xFFFF0000).to_bytes(4, "big"),)
    assert invoke(harness, app, profile, "element(bytes)", [b"\xfe\xab"], ["bytes"]) == (b"\x7d\xab",)
