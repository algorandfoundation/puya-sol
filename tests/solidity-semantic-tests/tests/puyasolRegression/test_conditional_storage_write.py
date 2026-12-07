"""Writes through a storage reference chosen at runtime.

`(c ? a1 : a2)[0] = 5` silently wrote a temporary copy in the named layout (storage unchanged), and
`.f = 7`, `.f++`, `+= 3`, `delete`, `.push(3)` and a mapping-entry branch crashed puya (conditional as
an lvalue). Slot storage selects the slot at runtime, including branches of different shapes and
references returned by a call. Expectations: legacy and via-IR solc 0.8.34 (fresh deployment per
case).
"""
import pytest

from framework import as_int

WRITE = "puyasolRegression/contracts/conditional_storage_write.sol"
MIXED = "puyasolRegression/contracts/conditional_storage_mixed.sol"
RETURNED = "puyasolRegression/contracts/returned_storage_write.sol"
CASES = {
    "ct1": ([7, 0], [0, 7]),  # field write
    "ct2": ([5, 2], [1, 5]),  # dynamic array element (was a silent copy)
    "ct3": ([2, 1], [1, 2]),  # push
    "ct4": ([1, 0], [0, 1]),  # ++
    "ct5": ([0, 4], [4, 0]),  # delete
    "ct6": ([9, 0], [0, 9]),  # fixed array element (was a silent copy)
    "ct7": ([3, 0], [0, 3]),  # +=
    "ct8": ([4, 0], [0, 4]),  # mapping-entry branches
}


def pair(result):
    return [as_int(v) for v in result.abi_return]


@pytest.mark.parametrize("name", list(CASES))
@pytest.mark.parametrize("cond", [True, False])
def test_write_through_conditional_reference(harness, name, cond):
    app = harness.deploy(harness.compile(WRITE), "ConditionalStorageWrite",
                         extra_funding_microalgos=4_000_000)
    assert pair(harness.call(app, f"{name}(bool)", cond)) == CASES[name][0 if cond else 1]


@pytest.mark.parametrize("source,name,expected", [
    # One deployment, write(true) then write(false): the second write adds to the first.
    pytest.param(MIXED, "ConditionalStorageMixed", {True: [7, 0], False: [7, 7]}, id="mixed-branches"),
    pytest.param(RETURNED, "ReturnedStorageWrite", {True: [5, 0], False: [5, 5]}, id="returned-reference"),
])
def test_mixed_and_returned_references(harness, source, name, expected):
    app = harness.deploy(harness.compile(source), name, extra_funding_microalgos=4_000_000)
    for cond in (True, False):
        assert pair(harness.call(app, "write(bool)", cond)) == expected[cond]
