"""Absent storage defaults at bounded projections, without allocating state."""

import pytest

from framework.dual import dual_call
from framework.storage_keys import app_box_names


def _call(harness, app, abi, sig, args=(), returns=(), revert=False):
    return dual_call(harness, app, abi, sig, args, returns, reverts=revert, extra_fee=30_000, budget_pool=14,
                     signed=True, types=["uint256"] * len(args)) or ()


@pytest.mark.parametrize("abi", ["arc4", "evm"])
@pytest.mark.parametrize("via_yul_behavior", [False, True])
def test_lazy_fixed_mapping_windows(harness, abi, via_yul_behavior):
    app = harness.compile_and_deploy("puyasolRegression/contracts/rev_2_lazy_fixed_boxes.sol",
                                     extra_args=["--contract-abi", abi], fund_wei=50_000_000,
                                     via_yul_behavior=via_yul_behavior)
    def call(sig, *args, returns=("uint256",), revert=False):
        return _call(harness, app, abi, sig, args, returns, revert)

    empty_pair = (0, 0, 0, bytes(3))
    pair_types = ("int128", "uint16", "bool", "bytes3")
    # The counters' page is the only box a read path may create.
    assert call("effectful(uint256,uint256)", 7, 128, returns=("uint256",) * 3) == (0, 1, 1)
    boxes = app_box_names(harness, app)
    for key in (7, 9):
        for sig, index in (("edge(uint256,uint256)", 127), ("above(uint256,uint256)", 128),
                           ("cap(uint256,uint256)", 1023), ("readAbove(uint256,uint256)", 128),
                           ("viaAlias(uint256,uint256)", 128)):
            assert call(sig, key, index) == (0,)
        for sig in ("nested(uint256,uint256,uint256)", "readNested(uint256,uint256,uint256)"):
            assert call(sig, key, 1, 128) == (0,)
        for sig in ("pairs(uint256,uint256)", "readPair(uint256,uint256)", "copyPair(uint256,uint256)",
                    "assignPair(uint256,uint256)", "argumentPair(uint256,uint256)", "returnPair(uint256,uint256)"):
            assert call(sig, key, 256, returns=pair_types) == empty_pair
    assert app_box_names(harness, app) == boxes

    for sig in ("above(uint256,uint256)", "readAbove(uint256,uint256)", "viaAlias(uint256,uint256)"):
        for index in (129, 2**64, 2**200):
            call(sig, 7, index, revert=True)
    for sig in ("nested(uint256,uint256,uint256)", "readNested(uint256,uint256,uint256)"):
        for i, j in ((2, 0), (0, 129), (1, 2**200)):
            call(sig, 7, i, j, revert=True)
    assert app_box_names(harness, app) == boxes

    call("addAbove(uint256,uint256,uint256)", 7, 128, 11, returns=())
    call("setEdge(uint256,uint256,uint256)", 7, 127, 22, returns=())
    call("setCap(uint256,uint256,uint256)", 7, 1023, 33, returns=())
    call("setNested(uint256,uint256,uint256,uint256)", 7, 1, 128, 44, returns=())
    call("setPair(uint256,uint256)", 7, 256, returns=())
    written_boxes = app_box_names(harness, app)
    assert call("above(uint256,uint256)", 7, 128) == (11,)
    assert call("viaAlias(uint256,uint256)", 7, 128) == (11,)
    assert call("edge(uint256,uint256)", 7, 127) == (22,)
    assert call("cap(uint256,uint256)", 7, 1023) == (33,)
    assert call("nested(uint256,uint256,uint256)", 7, 1, 128) == (44,)
    for sig in ("pairs(uint256,uint256)", "readPair(uint256,uint256)", "copyPair(uint256,uint256)",
                "assignPair(uint256,uint256)", "argumentPair(uint256,uint256)", "returnPair(uint256,uint256)"):
        assert call(sig, 7, 256, returns=pair_types) == (-32769, 65535, 1, bytes.fromhex("123456"))
        assert call(sig, 9, 256, returns=pair_types) == empty_pair
    assert call("effectful(uint256,uint256)", 7, 128, returns=("uint256",) * 3) == (11, 2, 2)
    assert app_box_names(harness, app) == written_boxes
    # An inner index cannot reach the next row, even though that byte offset
    # would still be inside the enclosing box. Writes must also revert.
    call("setNested(uint256,uint256,uint256,uint256)", 7, 0, 129, 99, returns=(), revert=True)
    assert call("nested(uint256,uint256,uint256)", 7, 1, 0) == (0,)

    # Whole-value `clear` touches 644 sparse words, past a group's box references.
    call("clearWritten(uint256)", 7, returns=())
    cleared_boxes = app_box_names(harness, app)
    assert call("readAbove(uint256,uint256)", 7, 128) == (0,)
    assert call("nested(uint256,uint256,uint256)", 7, 1, 128) == (0,)
    assert call("pairs(uint256,uint256)", 7, 256, returns=pair_types) == empty_pair
    assert app_box_names(harness, app) == cleared_boxes
    call("setAbove(uint256,uint256,uint256)", 7, 128, 55, returns=())
    assert call("above(uint256,uint256)", 7, 128) == (55,)
    assert call("above(uint256,uint256)", 9, 128) == (0,)


@pytest.mark.parametrize("abi", ["arc4", "evm"])
@pytest.mark.parametrize("via_yul_behavior", [False, True])
def test_lazy_fixed_struct_projections(harness, abi, via_yul_behavior):
    app = harness.compile_and_deploy("puyasolRegression/contracts/rev_2_lazy_struct_box.sol",
                                     extra_args=["--contract-abi", abi], fund_wei=5_000_000,
                                     via_yul_behavior=via_yul_behavior)
    boxes = app_box_names(harness, app)
    assert _call(harness, app, abi, "roots(uint256)", (7,), ("uint256", "uint16")) == (0, 0)
    assert _call(harness, app, abi, "read(uint256)", (7,), ("uint256", "uint256", "uint16")) == (0, 0, 0)
    assert app_box_names(harness, app) == boxes
    _call(harness, app, abi, "set(uint256)", (7,))
    assert _call(harness, app, abi, "read(uint256)", (7,), ("uint256", "uint256", "uint16")) == (11, 22, 33)
    _call(harness, app, abi, "clear(uint256)", (7,))
    boxes = app_box_names(harness, app)
    assert _call(harness, app, abi, "read(uint256)", (7,), ("uint256", "uint256", "uint16")) == (0, 0, 0)
    assert app_box_names(harness, app) == boxes


@pytest.mark.parametrize("abi", ["arc4", "evm"])
@pytest.mark.parametrize("via_yul_behavior", [False, True])
def test_deleted_pages_default_and_rewrite(harness, abi, via_yul_behavior):
    app = harness.compile_and_deploy("puyasolRegression/contracts/rev_2_lazy_pages.sol",
                                     extra_args=["--contract-abi", abi], fund_wei=30_000_000,
                                     postinit_budget_pool=14, via_yul_behavior=via_yul_behavior)
    def call(sig, *args, returns=("uint256",), revert=False):
        return _call(harness, app, abi, sig, args, returns, revert)

    call("clear()", returns=())
    boxes = app_box_names(harness, app)
    for sig in ("pages(uint256)", "read(uint256)"):
        for index in (0, 1023, 1024):
            assert call(sig, index) == (0,)
        for index in (1025, 2**64, 2**200):
            call(sig, index, revert=True)
    call("clearElement(uint256)", 1024, returns=())
    assert app_box_names(harness, app) == boxes
    call("add(uint256,uint256)", 1024, 11, returns=())
    call("set(uint256,uint256)", 1023, 22, returns=())
    assert call("pages(uint256)", 1024) == (11,)
    assert call("read(uint256)", 1023) == (22,)
    assert call("read(uint256)", 0) == (0,)
    call("clear()", returns=())
    boxes = app_box_names(harness, app)
    assert call("read(uint256)", 1023) == (0,)
    assert call("pages(uint256)", 1024) == (0,)
    assert app_box_names(harness, app) == boxes
    call("set(uint256,uint256)", 1024, 33, returns=())
    assert call("read(uint256)", 1024) == (33,)


@pytest.mark.parametrize("abi", ["arc4", "evm"])
def test_paged_array_references(harness, abi):
    # Formerly named-layout refusals; values match legacy and via-IR solc 0.8.34.
    source = "puyasolRegression/contracts/rev_2_lazy_unsupported_{}.sol"
    app = harness.compile_and_deploy(source.format("mapping_pages"), extra_args=["--contract-abi", abi],
                                     fund_wei=5_000_000)
    assert _call(harness, app, abi, "read(uint256,uint256)", (7, 1024), ("uint256",)) == (0,)
    _call(harness, app, abi, "write(uint256,uint256,uint256)", (7, 1024, 5))
    assert _call(harness, app, abi, "read(uint256,uint256)", (7, 1024), ("uint256",)) == (5,)
    assert _call(harness, app, abi, "read(uint256,uint256)", (8, 1024), ("uint256",)) == (0,)
    _call(harness, app, abi, "read(uint256,uint256)", (7, 1025), ("uint256",), revert=True)

    app = harness.compile_and_deploy(source.format("page_alias"), extra_args=["--contract-abi", abi],
                                     fund_wei=5_000_000)
    for index, value in ((1024, 6), (0, 3)):
        assert _call(harness, app, abi, "read(uint256)", (index,), ("uint256",)) == (0,)
        _call(harness, app, abi, "write(uint256,uint256)", (index, value))
        assert _call(harness, app, abi, "read(uint256)", (index,), ("uint256",)) == (value,)
        assert _call(harness, app, abi, "readDirect(uint256)", (index,), ("uint256",)) == (value,)
    _call(harness, app, abi, "read(uint256)", (1025,), ("uint256",), revert=True)
    _call(harness, app, abi, "write(uint256,uint256)", (1025, 1), revert=True)


def test_loops_whole_array_delete(harness):
    # The frontend's old 64-element cap is gone. Clearing all 644 sparse words
    # in this fixture still exceeds AVM box resources; exercise a bounded,
    # packed 129-element deletion at runtime instead.
    harness.compile("puyasolRegression/contracts/rev_2_lazy_fixed_boxes.sol")
    app = harness.compile_and_deploy(
        "puyasolRegression/contracts/storage_codec_correctness.sol", "StorageTraversalChecks",
        fund_wei=30_000_000)
    result = harness.call(app, "clearPacked()", extra_fee=30_000)
    assert result.abi_return is True


@pytest.mark.parametrize("abi", ["arc4", "evm"])
def test_interior_large_array_reference(harness, abi):
    app = harness.compile_and_deploy("puyasolRegression/contracts/rev_2_lazy_unsupported_interior_ref.sol",
                                     extra_args=["--contract-abi", abi], fund_wei=5_000_000)
    assert _call(harness, app, abi, "read(uint256)", (128,), ("uint256",)) == (0,)
    _call(harness, app, abi, "write(uint256,uint256)", (128, 9))
    assert _call(harness, app, abi, "read(uint256)", (128,), ("uint256",)) == (9,)
    assert _call(harness, app, abi, "readDirect(uint256,uint256)", (1, 128), ("uint256",)) == (9,)
    assert _call(harness, app, abi, "readDirect(uint256,uint256)", (0, 128), ("uint256",)) == (0,)
    _call(harness, app, abi, "read(uint256)", (129,), ("uint256",), revert=True)
    _call(harness, app, abi, "write(uint256,uint256)", (129, 1), revert=True)
