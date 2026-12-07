"""Yul functions that end the call (return/stop) are subroutines like every other Yul function.

They return (halted, offset, size) after their own values; a Yul caller passes the region up and
the Solidity frame finishes it (entry exit, ARC4 typed return, or a self-call frame's return).
Recursion that ends the call used to be a compile error. Expectations: legacy and via-IR solc 0.8.34.
"""
import pytest

from framework import as_int

SOURCE = "puyasolRegression/contracts/yul_terminating_functions.sol"
MODES = [
    pytest.param({}, id="via-ir"),
    pytest.param({"via_yul_behavior": False}, id="legacy"),
]


@pytest.fixture(params=MODES)
def app(harness, request):
    return harness.deploy(harness.compile(SOURCE, **request.param), "YulTerminatingFunctions",
                          extra_funding_microalgos=2_000_000)


def value(harness, app, sig, *args, **kwargs):
    return as_int(harness.call(app, sig, *args, **kwargs).abi_return)


def test_value_or_early_return(harness, app):
    assert value(harness, app, "pick(bool)", True) == 7
    assert value(harness, app, "pick(bool)", False) == 6


def test_nested_return_skips_the_rest(harness, app):
    assert value(harness, app, "nested(uint256)", 41) == 42
    assert value(harness, app, "counter()") == 0


def test_recursion_ending_the_call(harness, app):
    assert value(harness, app, "recurse(uint256)", 5) == 99


def test_stop_keeps_earlier_writes_only(harness, app):
    harness.call(app, "halt(uint256)", 12)
    assert value(harness, app, "counter()") == 12


def test_leave_returns_to_the_caller(harness, app):
    assert value(harness, app, "leaveEarly(bool)", True) == 2
    assert value(harness, app, "leaveEarly(bool)", False) == 1


def test_multi_word_typed_return(harness, app):
    assert [as_int(v) for v in harness.call(app, "pair(uint256)", 21).abi_return] == [21, 42]


def test_self_call_frame_returns_to_the_caller(harness, app):
    assert value(harness, app, "selfCall(uint256)", 4, extra_fee=10_000) == 1012


EVM_CASES = [
    pytest.param("pick(bool)", ["bool"], [True], ["uint256"], (7,), id="pick-early"),
    pytest.param("pick(bool)", ["bool"], [False], ["uint256"], (6,), id="pick-value"),
    pytest.param("nested(uint256)", ["uint256"], [41], ["uint256"], (42,), id="nested"),
    pytest.param("recurse(uint256)", ["uint256"], [5], ["uint256"], (99,), id="recurse"),
    pytest.param("leaveEarly(bool)", ["bool"], [True], ["uint256"], (2,), id="leave"),
    pytest.param("pair(uint256)", ["uint256"], [21], ["uint256", "uint256"], (21, 42), id="pair"),
    pytest.param("selfCall(uint256)", ["uint256"], [4], ["uint256"], (1012,), id="self-call"),
]


@pytest.mark.parametrize("sig,types,args,returns,expected", EVM_CASES)
def test_evm_profile(harness, sig, types, args, returns, expected):
    from eth_abi import decode, encode
    from framework.values import evm_selector

    app = harness.deploy(harness.compile(SOURCE, extra_args=["--contract-abi", "evm"]),
                         "YulTerminatingFunctions", extra_funding_microalgos=2_000_000)
    result = harness.call_raw(app, evm_selector(sig), extra_args=(encode(types, args),), extra_fee=20_000)
    prefix = bytes.fromhex("151f7c75")
    assert result.logs and result.logs[-1].startswith(prefix)
    assert decode(returns, result.logs[-1][len(prefix):]) == expected
