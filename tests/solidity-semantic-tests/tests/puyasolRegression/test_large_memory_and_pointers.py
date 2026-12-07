"""Memory objects beyond one 4 KB AVM value, and external function pointers inside memory
aggregates.

Expected values measured on solc 0.8.34 + py-evm (legacy and via-IR agree).
"""
import pytest
from framework.dual import invoke

PROFILES = pytest.mark.parametrize("profile", ["arc4", "evm"])
PROMOTION = pytest.mark.parametrize("promotion", [True, False], ids=["promoted", "no-promotion"])

LargeMemoryObjects = [
    ("many()", (), 375),
    ("manyConst()", (), 5),
    ("grow2d()", (), 203),
    ("growLoop(uint256)", (3,), 188),
    ("growStruct()", (), 94),
    ("growStrings()", (), 4103),
    ("growViaCall()", (), 206),
    ("fits()", (), 13),
    ("fitsNames()", (), 23),
]


@PROFILES
@PROMOTION
def test_large_memory_objects_use_the_arena(harness, profile, promotion):
    extra = ["--contract-abi", profile] + ([] if promotion else ["--no-memory-promotion"])
    arts = harness.compile("puyasolRegression/contracts/large_memory_objects.sol", extra_args=extra)
    app = harness.deploy(arts, "LargeMemoryObjects")
    got = {sig: invoke(harness, app, profile, sig, args) for sig, args, _ in LargeMemoryObjects}
    assert got == {sig: (want,) for sig, _, want in LargeMemoryObjects}


@PROFILES
@PROMOTION
@pytest.mark.parametrize("selectors", [False, True], ids=["route-selectors", "evm-selectors"])
def test_external_pointers_in_memory(harness, profile, promotion, selectors):
    extra = ["--contract-abi", profile, "--delegatable", "--delegate-calls"] + ([] if promotion else ["--no-memory-promotion"]) \
        + (["--evm-selectors"] if selectors else [])
    arts = harness.compile("puyasolRegression/contracts/pointers_in_memory.sol", extra_args=extra)
    app = harness.deploy(arts, "PointersInMemory")
    check = lambda sig, args=(), ret=("uint256",): invoke(harness, app, profile, sig, args, ret)
    assert check("inStruct(uint256)", [5]) == (6,)
    assert check("inArray(uint256)", [5]) == (6010,)
    assert check("fixedArray(uint256)", [5]) == (12,)
    assert check("identity()", [], ("bool", "bool", "bool")) == (1, 1, 1)
