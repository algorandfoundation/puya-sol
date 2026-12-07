"""Tuple components evaluate left to right, each value taken at its position.

A later component's side effects must not change an earlier component's
value; solc's legacy and via-IR pipelines agree on every case. Reference-typed
components keep reference semantics: storage is read when the tuple completes,
and a memory variable keeps its object unless a later component rebinds it.
"""
import pytest

SOURCE = "puyasolRegression/contracts/tuple_component_order.sol"
EXPECTED = {
    "tup()": [1, 1],
    "declTuple()": [1, 1],
    "assignTuple()": [5, 15],
    "assignValue()": [1, 7],
    "threeWay()": [1, 2, 2],
    "nestedAssign()": [1, 1, 2],
    "localTuple()": [1, 1],
    "memoryTuple()": [1, 1],
    "mappingTuple()": [1, 1],
    "structField()": [1, 1],
    "viewAfterWrite()": [5, 15],
    "laterPure()": [1, 2],
    "marks()": [1, 2, 3],
    "statementTuple()": [1, 2],
    "memoryElement()": [[5], 5],
    "memoryRebind()": [[0], [0, 0]],
    "storageString()": ["new", "new"],
    "storageArray()": [[9], 9],
    "structCopy()": [1, 4],
}
MODES = [
    pytest.param({"via_yul_behavior": True}, id="via-ir"),
]


def _plain(value):
    return [_plain(item) for item in value] if isinstance(value, (list, tuple)) else value


@pytest.mark.parametrize("mode", MODES)
def test_tuple_components_evaluate_in_order(harness, mode):
    app = harness.deploy(harness.compile(SOURCE, **mode), "TupleOrder")
    results = {signature: _plain(harness.call(app, signature).abi_return) for signature in EXPECTED}
    results["tupBal(uint256)"] = _plain(harness.call(app, "tupBal(uint256)", 30).abi_return)
    assert results == {**EXPECTED, "tupBal(uint256)": [100, 70]}
