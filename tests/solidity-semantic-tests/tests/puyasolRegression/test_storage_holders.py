"""Solc 0.8.34/Cancun, legacy optimizer-off oracle confirms runtime results."""

import base64

import pytest
from Crypto.Hash import keccak

from framework import as_int
from framework.dual import dual_call


def _keccak(*words):
    return int.from_bytes(keccak.new(digest_bits=256, data=b"".join(w.to_bytes(32, "big") for w in words)).digest(), "big")


def _sparse_word(harness, app, slot):
    """A hashed word lives in the page box named by its slot with the low 6 bits cleared; the box holds the
    page's stored range (a start byte first when the range does not begin at word 0)."""
    box = harness.localnet.algod.application_box_by_name(app.app_id, (slot & ~63).to_bytes(32, "big"))
    value = base64.b64decode(box["value"])
    start, body = (value[0], value[1:]) if len(value) % 32 == 1 else (0, value)
    at = slot % 64 - start
    return int.from_bytes(body[32 * at:32 * (at + 1)], "big") if 0 <= at < len(body) // 32 else 0


def _call(harness, app, abi, signature, args=(), returns=("bool",), revert=False):
    return tuple(map(as_int, dual_call(harness, app, abi, signature, args, returns, reverts=revert, extra_fee=30_000,
                                       budget_pool=14, types=["uint256"] * len(args)) or ()))


@pytest.mark.parametrize("abi", ["arc4", "evm"])
@pytest.mark.parametrize("via_yul_behavior", [False, True])
def test_storage_holder_paths(harness, abi, via_yul_behavior):
    artifacts = harness.compile(
        "puyasolRegression/contracts/rev_2_storage_holders.sol",
        extra_args=["--contract-abi", abi],
        via_yul_behavior=via_yul_behavior,
    )
    app = harness.deploy(artifacts, "StorageHolders", fund_wei=20_000_000)
    for signature in ("roots()", "nested()", "mappingValues()", "arrays()", "getters()", "effectful()"):
        assert _call(harness, app, abi, signature) == (1,)
    for index, expected in ((0, 401), (1, 402)):
        assert _call(harness, app, abi, "fixedMaps(uint256,uint256)", (index, 3), ("uint256",)) == (expected,)
    for index, expected in ((0, 403), (1, 404)):
        assert _call(harness, app, abi, "dynamicMaps(uint256,uint256,uint256)",
                     (index, 0, 3), ("uint256",)) == (expected,)
    def boxes():
        return {box["name"] for box in harness.localnet.algod.application_boxes(app.app_id).get("boxes", [])}

    before = boxes()
    for index in (2, 2**64, 2**200):
        _call(harness, app, abi, "invalid(uint256)", (index,), ("uint256",), revert=True)
        _call(harness, app, abi, "fixedMaps(uint256,uint256)", (index, 3), ("uint256",), revert=True)
    assert boxes() == before

    # Solc slots: a 0–1, ab 2–3, abc 4, root 5–8, fixedMaps 15–16, dynamicMaps 17.
    dyn_row = _keccak(_keccak(17) + 1)
    checks = {(1, 1): 44, (1, 3): 55, (1, 4): 33, (1, 6): 105, (1, 8): 106, (3, 16): 402, (3, dyn_row): 404}
    for (key, slot), expected in checks.items():
        assert _sparse_word(harness, app, _keccak(key, slot)) == expected

    assert _call(harness, app, abi, "references()") == (1,)


def test_storage_holder_slot_coordinates(harness):
    # Entries hash solc's slot, independent of member names; `layout at` moves the root.
    artifacts = harness.compile("puyasolRegression/contracts/rev_2_storage_holders.sol")
    for contract, slot in (("HolderOriginal", 1), ("HolderRenamed", 1), ("HolderWide", 2**200)):
        app = harness.deploy(artifacts, contract, fund_wei=5_000_000)
        harness.call(app, "write(uint256,uint256)", 7, 17)
        assert _sparse_word(harness, app, _keccak(7, slot)) == 17


@pytest.mark.parametrize("abi", ["arc4", "evm"])
@pytest.mark.parametrize("via_yul_behavior", [False, True])
def test_storage_holder_alias_lifetime(harness, abi, via_yul_behavior):
    artifacts = harness.compile(
        "puyasolRegression/contracts/rev_2_holder_aliases.sol",
        extra_args=["--contract-abi", abi],
        via_yul_behavior=via_yul_behavior,
    )
    app = harness.deploy(artifacts, "HolderAliases", fund_wei=10_000_000)
    assert _call(harness, app, abi, "aliases()") == (1,)
    assert _call(harness, app, abi, "returnedRefs()") == (1,)
    assert _call(harness, app, abi, "reboundAlias()") == (1,)
    assert _call(harness, app, abi, "tupleRebind()") == (1,)


@pytest.mark.parametrize("path", ["array", "field", "return", "named"])
@pytest.mark.parametrize("abi", ["arc4", "evm"])
def test_interior_holder_reference(harness, path, abi):
    source = f"puyasolRegression/contracts/rev_2_holder_interior_{path}.sol"
    artifacts = harness.compile(source, extra_args=["--contract-abi", abi])
    app = harness.deploy(artifacts, "HolderInterior", fund_wei=5_000_000)
    assert _call(harness, app, abi, "run()") == (1,)


@pytest.mark.parametrize("abi", ["arc4", "evm"])
@pytest.mark.parametrize("via_yul_behavior", [False, True])
def test_storage_holder_nested_library_reference(harness, abi, via_yul_behavior):
    artifacts = harness.compile(
        "storage/contracts/storage_ref_returned_nested.sol",
        extra_args=["--contract-abi", abi],
        via_yul_behavior=via_yul_behavior,
    )
    app = harness.deploy(artifacts, "C", fund_wei=5_000_000)
    for value in (42, 99):
        _call(harness, app, abi, "mutate(uint256,uint256,uint256)", (1, 5, value), ())
        assert _call(harness, app, abi, "read(uint256,uint256)", (1, 5), ("uint256",)) == (value,)
    for args in ((1, 6), (2, 5)):
        assert _call(harness, app, abi, "read(uint256,uint256)", args, ("uint256",)) == (0,)


@pytest.mark.parametrize("abi", ["arc4", "evm"])
@pytest.mark.parametrize("via_yul_behavior", [False, True])
def test_storage_holder_transparent_wrappers(harness, abi, via_yul_behavior):
    artifacts = harness.compile(
        "puyasolRegression/contracts/rev_2_holder_wrappers.sol",
        extra_args=["--contract-abi", abi],
        via_yul_behavior=via_yul_behavior,
    )
    app = harness.deploy(artifacts, "HolderWrappers", fund_wei=10_000_000)
    assert _call(harness, app, abi, "run()") == (1,)
    # Solc: roots at slots 0, 3, 6, 7 (rows[1] at 10); Data.values is at relative slot 2.
    # Both wrapper ranks are transparent, including inside arrays/mappings.
    for base, expected in ((0, 125), (3, 123), (_keccak(3, 6), 111), (10, 32)):
        assert _sparse_word(harness, app, _keccak(1, base + 2)) == expected


@pytest.mark.parametrize("abi", ["arc4", "evm"])
@pytest.mark.parametrize("via_yul_behavior", [False, True])
def test_storage_slot_bindings(harness, abi, via_yul_behavior):
    artifacts = harness.compile(
        "puyasolRegression/contracts/rev_2_slot_bindings.sol",
        extra_args=["--contract-abi", abi],
        via_yul_behavior=via_yul_behavior,
    )
    app = harness.deploy(artifacts, "SlotBindings")
    assert _call(harness, app, abi, "run()") == (1,)
