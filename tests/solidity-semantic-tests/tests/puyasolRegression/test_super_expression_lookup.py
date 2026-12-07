"""Exact solc lookup must survive modifiers, constructors and captured references."""

import pytest

from framework.dual import dual_call


def _call(harness, app, abi, signature, args=()):
    # These fixtures only expose scalar arguments and one scalar return.
    (value,) = dual_call(harness, app, abi, signature, args, extra_fee=20_000 if abi == "evm" else 0, budget_pool=0)
    return value


@pytest.mark.parametrize("via_ir", [False, True], ids=["legacy", "via-ir"])
@pytest.mark.parametrize("abi", ["arc4", "evm"])
def test_super_expression_lookup(harness, via_ir, abi):
    app = harness.compile_and_deploy(
        "puyasolRegression/contracts/super_expression_lookup.sol",
        contract_name="SuperExpressionLookup",
        via_yul_behavior=via_ir,
        extra_args=["--contract-abi", abi],
    )
    # Independently executed with solc 0.8.34 in both code-generation pipelines.
    for method, args, expected in (
        ("combined()", (), 1357),
        ("modifierArgument()", (), 5),
        ("inheritedVirtual()", (), 7),
        ("trace()", (), 1),
        ("mixedCalls()", (), 35571),
        ("localPointers()", (), 517),
        ("passedPointers()", (), 517),
        ("selfPointer()", (), 7),
        ("publicBasePointer()", (), 1),
        ("returnedPointers()", (), 13),
        ("dynamicPointer(bool)", (True,), 5),
        ("dynamicPointer(bool)", (False,), 1),
        ("sameImplementation()", (), 1),
        ("memoryModifiers(uint256)", (1,), 1111),
        ("memoryModifiers(uint256)", (20,), 1130),
    ):
        assert _call(harness, app, abi, method, args) == expected, method


@pytest.mark.parametrize("via_ir", [False, True], ids=["legacy", "via-ir"])
@pytest.mark.parametrize("abi", ["arc4", "evm"])
def test_super_constructor_expressions(harness, via_ir, abi):
    app = harness.compile_and_deploy(
        "puyasolRegression/contracts/super_expression_lookup.sol",
        contract_name="SuperConstructorExpressions",
        via_yul_behavior=via_ir,
        extra_args=["--contract-abi", abi],
    )
    for method, expected in (
        ("argument()", 5), ("leftInit()", 1), ("leftBody()", 1),
        ("rightInit()", 3), ("rightBody()", 3),
        ("leafInit()", 5), ("modifierValue()", 5),
    ):
        assert _call(harness, app, abi, method) == expected, method
