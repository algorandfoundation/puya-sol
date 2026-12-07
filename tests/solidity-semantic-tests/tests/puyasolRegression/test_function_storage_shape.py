"""Storage shape follows solc arrays/members even for non-ABI function types."""

import pytest

from framework import as_int
from framework.dual import dual_call


def _call(harness, app, abi, signature, args=(), returns=()):
    return tuple(map(as_int, dual_call(harness, app, abi, signature, args, returns, extra_fee=30_000,
                                       budget_pool=14, types=["uint256"] * len(args))))

@pytest.mark.parametrize("abi", ["arc4", "evm"])
@pytest.mark.parametrize("via_yul_behavior", [False, True])
def test_dynamic_internal_function_storage(harness, abi, via_yul_behavior):
    artifacts = harness.compile(
        "puyasolRegression/contracts/rev_2_function_storage_shape.sol",
        extra_args=["--contract-abi", abi],
        via_yul_behavior=via_yul_behavior,
    )
    app = harness.deploy(artifacts, "FunctionStorageShape", fund_wei=10_000_000)

    def call(signature, args=(), returns=()):
        return _call(harness, app, abi, signature, args, returns)

    for _ in range(2):
        call("setup()")
        assert call("lengths()", returns=("uint256",) * 5 + ("uint16",) * 2) == (3, 1, 0, 1, 1, 7, 9)
        assert call("valuesA(uint256)", (5,), ("uint256",) * 4) == (10, 8, 10, 8)
        assert call("valuesB(uint256)", (5,), ("uint256",) * 4) == (10, 8, 8, 18)
        call("mutate()")
        assert call("changed(uint256)", (5,), ("uint256",) * 5) == (2, 8, 10, 10, 10)


@pytest.mark.parametrize("abi", ["arc4", "evm"])
def test_interior_dynamic_array_reference(harness, abi):
    # Formerly a named-layout refusal; lengths match legacy and via-IR solc 0.8.34.
    source = "puyasolRegression/contracts/rev_2_function_storage_interior{}.sol"
    app = harness.compile_and_deploy(source.format(""), extra_args=["--contract-abi", abi], fund_wei=5_000_000)
    for expected in ((1, 1, 1), (2, 2, 0)):
        _call(harness, app, abi, "nested()")
        assert _call(harness, app, abi, "lengths()", returns=("uint256",) * 3) == expected
    app = harness.compile_and_deploy(source.format("_field"), extra_args=["--contract-abi", abi],
                                     fund_wei=5_000_000)
    for expected in (1, 2):
        _call(harness, app, abi, "member()")
        assert _call(harness, app, abi, "length()", returns=("uint256",)) == (expected,)
