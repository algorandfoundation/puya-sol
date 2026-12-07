"""O11: `uint256` for-counters narrowed to uint64, and the shapes
that keep the wide form (a uint256 bound, a body write, assembly)."""
from framework import as_int

FIXTURE = "puyasolRegression/contracts/narrowed_counter.sol"


def test_narrowed_counter_shapes(harness):
    app = harness.compile_and_deploy(FIXTURE, "NC")
    assert as_int(harness.call(app, "sumIdx(uint256[])", [5, 7, 9]).abi_return) == 25
    assert as_int(harness.call(app, "stepCont(uint64)", 10).abi_return) == 2007
    assert as_int(harness.call(app, "early(uint64)", 20).abi_return) == 8
    assert as_int(harness.call(app, "nested(uint64,uint64)", 3, 2).abi_return) == 63
    assert as_int(harness.call(app, "brkCall()").abi_return) == 55
    result = harness.call(app, "mapKey(uint64)", 5)
    assert as_int(result.abi_return) == 4
    assert any(log.endswith((4).to_bytes(32, "big")) for log in result.logs)
    assert as_int(harness.call(app, "wideBound(uint256)", 10).abi_return) == 45
    assert as_int(harness.call(app, "bodyWrite(uint64)", 6).abi_return) == 12
    assert as_int(harness.call(app, "unch(uint64)", 5).abi_return) == 10
    assert as_int(harness.call(app, "asmBody(uint64)", 4).abi_return) == 12
    assert as_int(harness.call(app, "cmp(uint64,uint256)", 6, 3).abi_return) == 3
    assert as_int(harness.call(app, "enc(uint64)", 2).abi_return) == 65
    assert as_int(harness.call(app, "noInit(uint64)", 5).abi_return) == 10
