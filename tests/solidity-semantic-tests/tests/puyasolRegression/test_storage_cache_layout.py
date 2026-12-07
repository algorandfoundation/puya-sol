"""storage/: word cache keys, nested fixed-array layout, transient index, bytes writes.
Expectations: solc 0.8.37 on the EVM, legacy and via-IR (identical)."""
from framework import as_int

FIXTURE = "puyasolRegression/contracts/storage_cache_layout.sol"


def plain(value):
    return [plain(item) for item in value] if isinstance(value, (list, tuple)) else value


def test_cache_key_after_reassignment(harness, via_ir):
    app = harness.compile_and_deploy(FIXTURE, "StoreWalk", via_yul_behavior=via_ir)
    harness.call(app, "link(uint256,uint256)", 1, 2)
    assert as_int(harness.call(app, "walk(uint256,uint256)", 1, 9).abi_return) == 0
    assert [as_int(harness.call(app, "val(uint256)", k).abi_return) for k in (1, 2)] == [9, 0]
    assert as_int(harness.call(app, "step(uint256,uint256)", 5, 7).abi_return) == 0


def test_nested_single_element_arrays(harness, via_ir):
    app = harness.compile_and_deploy(FIXTURE, "StoreNested", via_yul_behavior=via_ir)
    assert plain(harness.call(app, "readWhole()").abi_return) == [[[0], [5], [0]]]
    assert [as_int(v) for v in harness.call(app, "writeWhole()").abi_return] == [0, 0, 9]
    assert as_int(harness.call(app, "deleteWhole()").abi_return) == 0


def test_transient_toggle_keeps_index(harness, via_ir):
    app = harness.compile_and_deploy(FIXTURE, "StoreTransient", via_yul_behavior=via_ir)
    assert as_int(harness.call(app, "toggle(uint256)", 3).abi_return) == 3
    # Each clear used to re-append the key: past ~990 toggles the index outgrew a box.
    assert as_int(harness.call(app, "toggle(uint256)", 1100, extra_fee=200_000).abi_return) == 1100


def test_bytes_short_long_writes(harness, via_ir):
    app = harness.compile_and_deploy(FIXTURE, "StoreBytes", via_yul_behavior=via_ir)
    assert [bytes(v) for v in harness.call(app, "cycle(uint256)", 1).abi_return] \
        == [b"abc", b"0123456789012345678901234567890123456789", b"x"]
    assert as_int(harness.call(app, "shrink(uint256)", 2).abi_return) == 0
