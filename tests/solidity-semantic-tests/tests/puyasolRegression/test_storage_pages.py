"""The storage format: a word lives in the page box named by its slot with the low 6 bits cleared (64 words, 2 KiB:
one box reference). A hashed page holds only its stored range, from the first word written (a 1-byte start when
that start is not word 0): zeros never allocate, and zeros reaching the range's end give the words back (the box,
once nothing else is stored). A declared page (slots below 2^16) holds its words from word 0 and keeps them.
Assembly and typed code address the same words."""

import base64

import pytest
from algosdk.error import AlgodHTTPError
from Crypto.Hash import keccak

from framework import as_int

CALL = {"extra_fee": 1_000_000, "budget_pool": 16}


def _keccak(*words):
    return int.from_bytes(keccak.new(digest_bits=256, data=b"".join(w.to_bytes(32, "big") for w in words)).digest(), "big")


def _entry(k, slot=0):
    return _keccak(k, slot)


def _key_at(offset, slot=0):
    """A mapping key whose entry starts at word `offset` of its page."""
    return next(k for k in range(1, 10_000) if _entry(k, slot) % 64 == offset)


def _page(harness, app, slot):
    """(start, words) of the page box holding `slot`, or None when there is no box."""
    try:
        box = harness.localnet.algod.application_box_by_name(app.app_id, (slot & ~63).to_bytes(32, "big"))
    except AlgodHTTPError:
        return None
    value = base64.b64decode(box["value"])
    start, body = (value[0], value[1:]) if len(value) % 32 == 1 else (0, value)
    assert len(body) % 32 == 0 and body
    return start, [int.from_bytes(body[i:i + 32], "big") for i in range(0, len(body), 32)]


def _ints(result):
    value = result.abi_return
    return tuple(map(as_int, value)) if isinstance(value, (list, tuple)) else as_int(value)


@pytest.mark.parametrize("via_ir", [False, True], ids=["legacy", "via-ir"])
def test_storage_pages(harness, via_ir):
    artifacts = harness.compile("puyasolRegression/contracts/storage_pages.sol", via_yul_behavior=via_ir)
    app = harness.deploy(artifacts, "StoragePages", extra_funding_microalgos=20_000_000)
    call = lambda sig, *args: harness.call(app, sig, *args, **CALL)

    # A struct inside one page: writes below, above and on the range's edges.
    k = _key_at(3)
    e = _entry(k)
    call("setB(uint256,uint256)", k, 2)
    assert _page(harness, app, e) == (4, [2])
    call("setA(uint256,uint256)", k, 1)
    assert _page(harness, app, e) == (3, [1, 2])
    call("setD(uint256,uint256)", k, 4)
    assert _page(harness, app, e) == (3, [1, 2, 0, 4])
    assert _ints(call("get(uint256)", k)) == (1, 2, 0, 4)
    # A zero inside the range stays stored; one at its end drops the tail.
    call("setA(uint256,uint256)", k, 0)
    assert _page(harness, app, e) == (3, [0, 2, 0, 4])
    call("setD(uint256,uint256)", k, 0)
    assert _page(harness, app, e) == (3, [0, 2, 0])
    assert _ints(call("get(uint256)", k)) == (0, 2, 0, 0)
    # Zeros over the whole range: the box goes.
    call("clear(uint256)", k)
    assert _page(harness, app, e) is None
    assert _ints(call("get(uint256)", k)) == (0, 0, 0, 0)
    # Zeros outside a range: nothing stored.
    kz = _key_at(12)
    call("setB(uint256,uint256)", kz, 0)
    assert _page(harness, app, _entry(kz)) is None
    call("setB(uint256,uint256)", kz, 2)
    call("setA(uint256,uint256)", kz, 0)
    call("setD(uint256,uint256)", kz, 0)
    assert _page(harness, app, _entry(kz)) == (13, [2])

    # Below the start with a gap: zero words fill it.
    kg = _key_at(10)
    call("setD(uint256,uint256)", kg, 4)
    call("setA(uint256,uint256)", kg, 1)
    assert _page(harness, app, _entry(kg)) == (10, [1, 0, 0, 4])
    # A span starting below the range and reaching into it.
    ks = _key_at(8)
    call("setD(uint256,uint256)", ks, 4)
    call("setAll(uint256,uint256,uint256,uint256,uint256)", ks, 1, 2, 3, 5)
    assert _page(harness, app, _entry(ks)) == (8, [1, 2, 3, 5])
    assert _ints(call("get(uint256)", ks)) == (1, 2, 3, 5)

    # A lone word written again: in place; zeroed: its box goes.
    kw = _key_at(5, 3)
    call("setW(uint256,uint256)", kw, 7)
    assert _page(harness, app, _entry(kw, 3)) == (5, [7])
    call("setW(uint256,uint256)", kw, 8)
    assert _page(harness, app, _entry(kw, 3)) == (5, [8])
    call("setW(uint256,uint256)", kw, 0)
    assert _page(harness, app, _entry(kw, 3)) is None
    assert _ints(call("getW(uint256)", kw)) == 0

    # A range starting at word 0 has no start byte.
    k0 = _key_at(0)
    call("setAll(uint256,uint256,uint256,uint256,uint256)", k0, 5, 6, 7, 8)
    assert _page(harness, app, _entry(k0)) == (0, [5, 6, 7, 8])

    # A struct across two pages.
    k62 = _key_at(62)
    e62 = _entry(k62)
    call("setAll(uint256,uint256,uint256,uint256,uint256)", k62, 1, 2, 3, 4)
    assert _page(harness, app, e62) == (62, [1, 2])
    assert _page(harness, app, e62 + 2) == (0, [3, 4])
    assert _ints(call("get(uint256)", k62)) == (1, 2, 3, 4)

    # Assembly and typed code address the same words.
    call("rawWrite(uint256,uint256)", e62 + 3, 9)
    assert _ints(call("get(uint256)", k62)) == (1, 2, 3, 9)
    assert _ints(call("rawRead(uint256)", e62 + 1)) == 2
    call("clear(uint256)", k62)
    assert _page(harness, app, e62) is None and _page(harness, app, e62 + 2) is None
    assert _ints(call("get(uint256)", k62)) == (0, 0, 0, 0)

    # Dynamic array data across pages; its length in the declared page (from word 0, no start byte).
    call("pushN(uint256)", 130)
    assert _ints(call("sum()")) == (130 * 131 // 2, 130)
    data = _keccak(1)
    assert _page(harness, app, data + 129) is not None
    assert _page(harness, app, 1) == (0, [0, 130])
    call("popN(uint256)", 130)
    assert _ints(call("sum()")) == (0, 0)
    # Popped words give their pages back; the declared page keeps its (zero) length.
    assert _page(harness, app, data + 129) is None and _page(harness, app, data) is None
    assert _page(harness, app, 1) == (0, [0, 0])
    call("pushN(uint256)", 3)
    assert _ints(call("sum()")) == (6, 3)

    # A long string's data words.
    text = "pages keep only the words a contract writes, " * 3
    call("setS(string)", text)
    assert call("getS()").abi_return == text
    call("clearS()")
    assert call("getS()").abi_return == ""
    assert _page(harness, app, _keccak(2)) is None

    # Assembly on declared slots: a page from word 0, kept when zeroed; unwritten words read as zero.
    assert _ints(call("rawRead(uint256)", 5)) == 0
    call("rawWrite(uint256,uint256)", 70, 5)
    assert _page(harness, app, 70) == (0, [0, 0, 0, 0, 0, 0, 5])
    assert _ints(call("rawRead(uint256)", 70)) == 5
    call("rawWrite(uint256,uint256)", 70, 0)
    assert _page(harness, app, 70) == (0, [0] * 7)
    assert _ints(call("rawRead(uint256)", 70)) == 0
