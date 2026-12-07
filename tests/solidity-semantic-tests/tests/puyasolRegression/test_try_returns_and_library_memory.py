"""Regression guards for inner-call returns and library memory writeback."""

from framework import as_int
from framework.values import as_ints


def test_try_success_return_bindings_follow_inner_call(harness):
    app = harness.compile_and_deploy(
        "puyasolRegression/contracts/try_returns.sol",
        contract_name="TryReturnsCaller")

    assert as_int(harness.call(
        app, "one(uint256)", 10, extra_fee=10_000).abi_return) == 18
    assert as_int(harness.call(
        app, "pair(uint256)", 10, extra_fee=10_000).abi_return) == 1112
    assert as_int(harness.call(
        app, "noReturns()", extra_fee=10_000).abi_return) == 123


def test_public_library_memory_parameter_is_a_copy(harness):
    # EVM ABI-encodes memory arguments of a public library call: the caller's
    # array is unchanged (legacy and via-IR solc 0.8.34).
    app = harness.compile_and_deploy(
        "puyasolRegression/contracts/public_library_memory.sol",
        contract_name="PublicLibraryMemoryCaller")

    assert as_ints(harness.call(app, "direct(uint256)", 40).abi_return) == (0, 0)
    assert as_ints(harness.call(app, "attached(uint256)", 50).abi_return) == (0, 0)
    assert as_ints(harness.call(app, "withReturn(uint256)", 60).abi_return) \
        == (121, 0, 0)
    assert as_ints(harness.call(
        app, "externalVisibility(uint256)", 70).abi_return) == (0, 0)
