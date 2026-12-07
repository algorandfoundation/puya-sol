"""Raw storage access derived from a mapping's `.slot`.

On EVM a mapping entry lives at keccak256(key . slot): `sload(keccak256(k . m.slot))` reads m[k]
(legacy and via-IR solc 0.8.34: rawGet/pointerGet 7 after set(5, 7); rawSet(6, 9) then get(6) is 9).
Slot storage keeps EVM slots, so raw and typed access agree.
"""
from framework import as_int

SOURCE = "puyasolRegression/contracts/mapping_slot_raw_access.sol"


def test_slot_layout_matches_evm(harness):
    app = harness.deploy(harness.compile(SOURCE), "MappingSlotRaw", extra_funding_microalgos=2_000_000)
    harness.call(app, "set(uint256,uint256)", 5, 7)
    assert as_int(harness.call(app, "rawGet(uint256)", 5).abi_return) == 7
    assert as_int(harness.call(app, "pointerGet(uint256)", 5).abi_return) == 7
    harness.call(app, "rawSet(uint256,uint256)", 6, 9)
    assert as_int(harness.call(app, "get(uint256)", 6).abi_return) == 9
