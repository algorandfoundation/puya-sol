"""A signed mapping key computed by arithmetic names the same entry as the key passed as a parameter.

int8…int56 values travel in a uint64 in two forms — N-bit results of arithmetic and 64-bit two's
complement from parameters and literals — and the named layout derived key bytes from whichever
form arrived. Expectations: legacy and via-IR solc 0.8.34 agree.
"""
import pytest

from framework import as_int

SOURCE = "puyasolRegression/contracts/signed_mapping_keys.sol"
READS = [
    ("crossNext(int24,int24)", (-60, 60), 5),
    ("viaSub(int24,int24)", (-100, 20), 5),
    ("viaUnchecked(int24,int24)", (-100, 20), 5),
    ("viaCompound(int24,int24)", (-100, 20), 5),
    ("viaIncrement(int24)", (-121,), 5),
    ("viaMemory(int24)", (-119,), 5),
    ("viaLiteral()", (), 5),
    ("viaTick(int24)", (-4,), 3),
    ("viaSmall(int8)", (-3,), 9),
]
MODES = [
    pytest.param({"via_yul_behavior": False}, id="legacy"),
    pytest.param({"via_yul_behavior": True}, id="via-ir"),
]


@pytest.mark.parametrize("mode", MODES)
def test_computed_signed_keys_reach_the_parameter_entry(harness, mode):
    app = harness.deploy(harness.compile(SOURCE, **mode), "SignedKeys")
    harness.call(app, "add(int24,uint256)", -120, 5)
    harness.call(app, "addTick(int24,uint256)", -5, 3)
    harness.call(app, "addSmall(int8,uint256)", -6, 9)
    results = {sig: as_int(harness.call(app, sig, *args).abi_return) for sig, args, _ in READS}
    assert results == {sig: expected for sig, _, expected in READS}
    harness.call(app, "writeComputed(int24,int24,uint256)", -60, 60, 7)
    assert as_int(harness.call(app, "liq(int24)", -120).abi_return) == 12
    assert as_int(harness.call(app, "small(int8)", -6).abi_return) == 9
