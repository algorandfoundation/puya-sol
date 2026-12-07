"""O11 (while loops): `uint256 i = ...; while (i < bound) { ...; i++ }` runs as a uint64 counter;
`continue`, a second write, a use after the loop, a uint256 bound and do-while keep the wide form."""
from framework import as_int

FIXTURE = "puyasolRegression/contracts/narrowed_while.sol"


def test_narrowed_while_shapes(harness):
    app = harness.compile_and_deploy(FIXTURE, "NW")
    assert as_int(harness.call(app, "whIdx(uint256[])", [5, 7, 9]).abi_return) == 25
    assert as_int(harness.call(app, "whStep(uint64)", 10).abi_return) == 12
    assert as_int(harness.call(app, "whBreak(uint64)", 100).abi_return) == 15
    assert as_int(harness.call(app, "whCont(uint64)", 7).abi_return) == 9
    assert as_int(harness.call(app, "whAfter(uint64)", 5).abi_return) == 15
    assert as_int(harness.call(app, "whWide(uint256)", 10).abi_return) == 45
    assert as_int(harness.call(app, "doWh(uint64)", 0).abi_return) == 0
    assert as_int(harness.call(app, "doWh(uint64)", 5).abi_return) == 10
    assert as_int(harness.call(app, "whNested(uint64,uint64)", 3, 2).abi_return) == 63
