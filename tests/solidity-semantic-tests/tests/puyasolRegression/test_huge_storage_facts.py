"""Solc layout facts are full-width even when whole values cannot fit on AVM."""

import pytest

from framework import as_int
from framework.dual import dual_call
from framework.storage_keys import app_box_names


def _call(harness, app, abi, signature, args=(), result_count=0, revert=False):
    return tuple(map(as_int, dual_call(harness, app, abi, signature, args, ["uint256"] * result_count,
                                       reverts=revert, extra_fee=20_000, budget_pool=0,
                                       types=["uint256"] * len(args)) or ()))


@pytest.mark.parametrize("abi", ["arc4", "evm"])
def test_huge_layout_facts_do_not_materialize_arrays(harness, abi):
    artifacts = harness.compile(
        "puyasolRegression/contracts/rev_2_huge_layout_facts.sol",
        extra_args=["--contract-abi", abi],
    )
    app = harness.deploy(artifacts)
    boxes = app_box_names(harness, app)
    layout = (2**200, 0, 1, 1 + 2**195)
    assert _call(harness, app, abi, "facts()", result_count=6) == (*layout, 7, 9)
    assert app_box_names(harness, app) == boxes
    _call(harness, app, abi, "change()")
    assert _call(harness, app, abi, "facts()", result_count=6) == (*layout, 11, 13)


@pytest.mark.parametrize("abi", ["arc4", "evm"])
def test_huge_sparse_elements_use_full_width_slots(harness, abi):
    app = harness.compile_and_deploy(
        "puyasolRegression/contracts/rev_2_huge_sparse_array.sol",
        extra_args=["--contract-abi", abi], fund_wei=1_000_000,
    )
    indices = (0, 2**130, 2**200 - 1)
    boxes = app_box_names(harness, app)
    for index in indices:
        assert _call(harness, app, abi, "values(uint256)", (index,), 1) == (0,)
    assert app_box_names(harness, app) == boxes
    for index, value in zip(indices, (11, 22, 33)):
        _call(harness, app, abi, "set(uint256,uint256)", (index, value))
    for index, value in zip(indices, (11, 22, 33)):
        assert _call(harness, app, abi, "values(uint256)", (index,), 1) == (value,)
    for index in (2**200, 2**255):
        _call(harness, app, abi, "values(uint256)", (index,), 1, revert=True)
        _call(harness, app, abi, "set(uint256,uint256)", (index, 99), revert=True)
