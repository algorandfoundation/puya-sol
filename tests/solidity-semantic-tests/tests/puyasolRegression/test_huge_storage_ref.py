"""Storage references to static
arrays too large for one AVM value.

Expectations measured on solc 0.8.34 + py-evm (legacy and via-IR agree).
"""
from functools import partial

import pytest
from framework.dual import dual_call, invoke

PROFILES = pytest.mark.parametrize("profile", ["arc4", "evm"])


send = partial(dual_call, returns=())  # a void method


@PROFILES
def test_storage_reference_to_huge_static_array(harness, profile):
    """Locals, tuple bindings, parameters, returns, modifier and function-pointer
    parameters of type uint256[4][2**240] storage are slot handles."""
    arts = harness.compile("puyasolRegression/contracts/huge_storage_ref.sol",
                           extra_args=["--contract-abi", profile])
    app = harness.deploy(arts, "HugeStorageRef")
    check = lambda sig, args=(), ret=("uint256",): invoke(harness, app, profile, sig, args, ret)
    top = 2**240 - 1
    # EVM: 5, 6, (11, 22), 7, (8, 0), (8, 9), 77, 12, 13, 10, (0, 0), (13, 0, 0, 0).
    assert check("local(uint256,uint256)", [top, 5]) == (5,)
    assert check("mapped(uint256,uint256,uint256)", [9, 2**200 - 1, 6]) == (6,)
    assert check("tuple(uint256)", [3], ("uint256", "uint256")) == (11, 22)
    assert check("viaParam(uint256,uint256)", [top, 7]) == (7,)
    assert check("viaReturn(bool,uint256,uint256)", [False, 4, 8], ("uint256", "uint256")) == (8, 0)
    assert check("viaReturn(bool,uint256,uint256)", [True, 4, 9], ("uint256", "uint256")) == (8, 9)
    assert check("reassign(uint256)", [5]) == (77,)
    assert check("viaModifier(uint256)", [3]) == (12,)
    assert check("viaModifier(uint256)", [3]) == (13,)
    assert check("viaPointer(uint256,uint256)", [6, 10]) == (10,)
    assert check("clear(uint256)", [top], ("uint256", "uint256")) == (0, 0)
    assert check("row(uint256)", [3], ["uint256"] * 4) == (13, 0, 0, 0)


@PROFILES
def test_storage_boundary_row_wraps_past_slot_space(harness, profile):
    """A uint256[256] row whose slots wrap past 2**256: fill, partial literal
    assignment (clears the tail) and delete through local storage references."""
    arts = harness.compile("puyasolRegression/contracts/huge_storage_ref.sol",
                           extra_args=["--contract-abi", profile])
    app = harness.deploy(arts, "BoundaryRow")
    cells = lambda: invoke(harness, app, profile, "cells()", (), ["uint256"] * 5)
    # EVM: zeros; fill -> (32640, 0, 8, 9, 255); partial -> (495, 11, 99, 0, 0); clear -> zeros.
    assert cells() == (0, 0, 0, 0, 0)
    send(harness, app, profile, "fillArray()")
    assert cells() == (32640, 0, 8, 9, 255)
    send(harness, app, profile, "partialAssignArray()")
    assert cells() == (495, 11, 99, 0, 0)
    send(harness, app, profile, "clearArray()")
    assert cells() == (0, 0, 0, 0, 0)
