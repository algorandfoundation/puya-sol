"""Base-constructor memory arguments alias the caller's value.

Expected values measured on solc 0.8.34 + py-evm (legacy and via-IR agree).
"""
import pytest
from framework import Harness

SRC = "puyasolRegression/contracts/base_constructor_memory_args.sol"
CASES = [
    ("HeaderTop", {"baseSaw()": 9, "derivedSaw()": 42}),
    ("SpecTop", {"baseSaw()": 9}),
    ("PairTop", {"pairSaw()": 11, "pairAfter()": 18}),
    ("STop", {"sx()": 101, "sy()": 103}),
]


@pytest.mark.parametrize("promotion", [True, False], ids=["promoted", "no-promotion"])
@pytest.mark.parametrize("contract,expected", CASES, ids=[c[0] for c in CASES])
def test_base_ctor_memory_args_alias(harness: Harness, contract, expected, promotion):
    extra = [] if promotion else ["--no-memory-promotion"]
    app = harness.compile_and_deploy(SRC, contract, extra_args=extra)
    assert {sig: harness.call(app, sig).abi_return for sig in expected} == expected
