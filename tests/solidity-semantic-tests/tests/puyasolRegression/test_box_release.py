"""Zero writes give storage back: a hashed page left holding only zeros is deleted, and zeros reaching its stored
range's end shrink it, so the application's minimum balance falls; a declared page (slots below 2^16) keeps its
words (storage-format.md, "Zeros give storage back")."""

import base64

import pytest
from Crypto.Hash import keccak

from framework import as_int


def _boxes(harness, app):
    algod = harness.localnet.algod
    names = [b["name"] for b in algod.application_boxes(app.app_id).get("boxes", [])]
    out = {}
    for name in names:
        out[name] = len(base64.b64decode(algod.application_box_by_name(app.app_id, base64.b64decode(name))["value"]))
    return out


def _min_balance(harness, app):
    return harness.localnet.algod.account_info(app.app_addr).get("min-balance", 0)


def _declared(name):
    """A declared page: the 32-byte name of a slot below 2^16."""
    return base64.b64decode(name)[:30] == bytes(30)


def _objects(boxes):
    """The boxes that are not a declared page."""
    return {n: s for n, s in boxes.items() if not _declared(n)}


def _slot(*words):
    return int.from_bytes(keccak.new(digest_bits=256, data=b"".join(w.to_bytes(32, "big") for w in words)).digest(), "big")


def _start(slot):
    """The start byte a hashed page spends on a range beginning at `slot`'s word."""
    return 1 if slot % 64 else 0


def _call(harness, app, sig, *args):
    return harness.call(app, sig, *args, extra_fee=30_000, budget_pool=8)


def _int(harness, app, sig, *args):
    return as_int(_call(harness, app, sig, *args).abi_return)


@pytest.mark.parametrize("via_yul_behavior", [False, True], ids=["legacy", "via-ir"])
def test_zero_writes_release_boxes(harness, via_yul_behavior):
    artifacts = harness.compile("puyasolRegression/contracts/box_release.sol", via_yul_behavior=via_yul_behavior)
    app = harness.deploy(artifacts, "BoxRelease", fund_wei=20_000_000)
    base_boxes, base_mbr = _boxes(harness, app), _min_balance(harness, app)

    # A mapping value: written, then cleared (its one-word box goes).
    _call(harness, app, "setW(uint256,uint256)", 7, 5)
    assert len(_boxes(harness, app)) == len(base_boxes) + 1
    _call(harness, app, "setW(uint256,uint256)", 7, 0)
    assert _boxes(harness, app) == base_boxes and _min_balance(harness, app) == base_mbr
    assert _int(harness, app, "getW(uint256)", 7) == 0
    _call(harness, app, "setW(uint256,uint256)", 9, 0)          # zero to absent storage: nothing allocated
    assert _boxes(harness, app) == base_boxes

    # A struct: deleted at once.
    _call(harness, app, "setAll(uint256)", 1)
    assert _int(harness, app, "sum(uint256)", 1) == 10
    _call(harness, app, "clearAll(uint256)", 1)
    assert _boxes(harness, app) == base_boxes and _int(harness, app, "sum(uint256)", 1) == 0

    # A struct cleared field by field: the last word shrinks the box, a leading zero keeps it,
    # and once only zeros are left it goes. (Entry 2 of `m`, slot 1, starts inside its page.)
    start = _start(_slot(2, 1))
    assert start and _slot(2, 1) % 64 <= 60
    _call(harness, app, "setAll(uint256)", 2)
    grown = _boxes(harness, app)
    (name,) = set(grown) - set(base_boxes)
    assert grown[name] == 4 * 32 + start
    _call(harness, app, "clearD(uint256)", 2)
    assert _boxes(harness, app)[name] == 3 * 32 + start
    _call(harness, app, "clearA(uint256)", 2)
    assert _boxes(harness, app)[name] == 3 * 32 + start and _int(harness, app, "sum(uint256)", 2) == 5
    _call(harness, app, "clearC(uint256)", 2)
    assert _boxes(harness, app)[name] == 2 * 32 + start
    _call(harness, app, "clearB(uint256)", 2)
    assert name not in _boxes(harness, app) and _int(harness, app, "sum(uint256)", 2) == 0

    # An array: each pop drops its last word; the emptied data box goes.
    start = _start(_slot(2))
    assert start and _slot(2) % 64 <= 61
    for v in (11, 12, 13):
        _call(harness, app, "push(uint256)", v)
    added = set(_boxes(harness, app)) - set(base_boxes)
    # The length lives in the declared page of slot 2, the words in the data box.
    (data,) = {n for n in added if not _declared(n)}
    assert _boxes(harness, app)[data] == 3 * 32 + start
    _call(harness, app, "pop()")
    assert _boxes(harness, app)[data] == 2 * 32 + start and _int(harness, app, "at(uint256)", 1) == 12
    _call(harness, app, "pop()")
    _call(harness, app, "pop()")
    # The emptied data box goes; the declared page keeps the (zero) length.
    assert _objects(_boxes(harness, app)) == _objects(base_boxes) and _int(harness, app, "len()") == 0
    pages = set(_boxes(harness, app)) - set(_objects(_boxes(harness, app)))
    assert pages

    # Long bytes: deleted with its data box.
    _call(harness, app, "setBytes(uint256)", 100)
    assert _int(harness, app, "bytesLen()") == 100
    _call(harness, app, "clearBytes()")
    assert _int(harness, app, "bytesLen()") == 0
    assert _objects(_boxes(harness, app)) == _objects(base_boxes)
    # What stays is the declared page: its deposit is all the minimum balance gained.
    page_mbr = sum(2_500 + 400 * (len(base64.b64decode(n)) + size) for n, size in _boxes(harness, app).items()
                   if n not in base_boxes)
    assert _min_balance(harness, app) == base_mbr + page_mbr
