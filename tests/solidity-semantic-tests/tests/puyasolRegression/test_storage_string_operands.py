"""String storage operands read as values, at solc's point of evaluation.

Expectations: legacy and via-IR solc 0.8.34.
"""
import pytest

from framework import as_int
from framework.revert import Check, ErrorString
from framework.values import evm_selector

SOURCE = "puyasolRegression/contracts/storage_string_operands.sol"
MODES = [
    pytest.param({}, id="via-ir"),
    pytest.param({"via_yul_behavior": False}, id="legacy"),
]


def test_storage_string_reasons(harness):
    app = harness.deploy(harness.compile(SOURCE), "StorageStringReasons")
    harness.call(app, "add(string)", "alpha")
    for local, memory, reason in [("revertLocal", "revertMemory", ErrorString("alpha")),
                                  ("requireLocal", "requireMemory", ErrorString("alpha")),
                                  ("errorLocal", "errorMemory", Check("Bad"))]:
        got = harness.call(app, f"{local}(uint256)", 0, expect_revert=reason)
        want = harness.call(app, f"{memory}(string)", "alpha", expect_revert=reason)
        assert got.revert_data and got.revert_data == want.revert_data, local
    assert bytes(harness.call(app, "sigLocal(uint256)", 0).abi_return) == evm_selector("alpha")


@pytest.mark.parametrize("mode", MODES)
def test_storage_argument_read_point(harness, mode):
    app = harness.deploy(harness.compile(SOURCE, **mode), "LateStorageArgument")
    expected = "abc" if mode else "X"
    assert tuple(harness.call(app, "call()").abi_return) == (expected, 2)
    array, value = harness.call(app, "callArray()").abi_return
    assert [as_int(x) for x in array] == ([1] if mode else [1, 5]) and as_int(value) == 3
