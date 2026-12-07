"""Storage objects whose words move as spans: the data words of `bytes` (declared and mapping-held: written, grown
across a page boundary, shrunk, cleared), a dynamic array of structs with a bytes member (pushed, read into memory,
deleted), two-word and gapped structs in mappings, and a struct holding a dynamic array between two words. The
values read back are checked, and the page boxes hold exactly the stored words (zeros give storage back)."""

import base64

import pytest
from algosdk.error import AlgodHTTPError
from Crypto.Hash import keccak

from framework import as_int

CALL = {"extra_fee": 1_000_000, "budget_pool": 16}


def _keccak(*words):
    return int.from_bytes(keccak.new(digest_bits=256, data=b"".join(w.to_bytes(32, "big") for w in words)).digest(), "big")


def _pattern_hash(n, seed):
    """keccak256 of the fixture's pattern: the words seed * 1000003 + 7 * i, cut to n bytes."""
    data = b"".join(((seed * 1000003 + 7 * i) % (1 << 256)).to_bytes(32, "big") for i in range(0, n, 32))[:n]
    return int.from_bytes(keccak.new(digest_bits=256, data=data).digest(), "big")


def _key_fitting(slot, words):
    """A mapping key whose entry's `words` words stay on one page."""
    return next(k for k in range(1, 10_000) if _keccak(k, slot) % 64 + words <= 64)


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


def _words(harness, app, slot):
    page = _page(harness, app, slot)
    return None if page is None else len(page[1])


def _ints(result):
    value = result.abi_return
    return tuple(map(as_int, value)) if isinstance(value, (list, tuple)) else as_int(value)


@pytest.mark.parametrize("via_ir", [False, True], ids=["legacy", "via-ir"])
def test_storage_spans(harness, via_ir):
    artifacts = harness.compile("puyasolRegression/contracts/storage_spans.sol", via_yul_behavior=via_ir)
    app = harness.deploy(artifacts, "StorageSpans", extra_funding_microalgos=50_000_000)
    call = lambda sig, *args: harness.call(app, sig, *args, **CALL)
    get = lambda sig, *args: _ints(call(sig, *args))

    # Declared bytes: its data at keccak(0), word 35 of that page (29 words to the page's end).
    data = _keccak(0)
    assert data % 64 == 35
    call("setBlob(uint256,uint256)", 100, 1)
    assert get("blobLen()") == 100 and get("blobHash()") == _pattern_hash(100, 1) and get("blobByte(uint256)", 99) == ((1 * 1000003 + 7 * 96) >> (8 * 28)) & 0xFF
    assert _words(harness, app, data) == 4
    # Shrunk: the stale words go.
    call("setBlob(uint256,uint256)", 40, 2)
    assert get("blobLen()") == 40 and get("blobHash()") == _pattern_hash(40, 2)
    assert _words(harness, app, data) == 2
    # Grown across the page boundary: 66 words, 29 on the first page and 37 on the next.
    call("setBlob(uint256,uint256)", 2100, 3)
    assert get("blobLen()") == 2100 and get("blobHash()") == _pattern_hash(2100, 3) and get("blobByte(uint256)", 2099) == ((3 * 1000003 + 7 * 2080) >> (8 * 12)) & 0xFF
    assert _words(harness, app, data) == 29 and _words(harness, app, data + 29) == 37
    # Back to the short form: both data pages go.
    call("setBlob(uint256,uint256)", 10, 4)
    assert get("blobLen()") == 10 and get("blobHash()") == _pattern_hash(10, 4)
    assert _page(harness, app, data) is None and _page(harness, app, data + 29) is None
    # And an empty value.
    call("setBlob(uint256,uint256)", 0, 0)
    assert get("blobLen()") == 0

    # Mapping-held bytes: the data slot is hashed at runtime.
    entry = _keccak(7, 1)
    data7 = _keccak(entry)
    call("setBlobs(uint256,uint256,uint256)", 7, 100, 5)
    assert get("blobsLen(uint256)", 7) == 100 and get("blobsHash(uint256)", 7) == _pattern_hash(100, 5)
    first = min(4, 64 - data7 % 64)
    assert _words(harness, app, data7) == first and (first == 4 or _words(harness, app, data7 + first) == 4 - first)
    call("setBlobs(uint256,uint256,uint256)", 7, 0, 0)
    assert get("blobsLen(uint256)", 7) == 0 and _page(harness, app, data7) is None

    # A dynamic array of structs with a bytes member: parent, target and the data's head word form one run.
    who = app.app_addr
    base = _keccak(2)
    sizes = [(4, 11), (36, 12), (260, 13)]
    for i, (n, seed) in enumerate(sizes):
        call("push(int256,address,uint256,uint256)", -1 - i, who, n, seed)
    assert get("count()") == 3
    for i, (n, seed) in enumerate(sizes):
        parent, target, length, digest = call("read(uint256)", i).abi_return
        assert as_int(parent) % (1 << 256) == (-1 - i) % (1 << 256) and as_int(target) == as_int(who)
        assert as_int(length) == n and as_int(digest) == _pattern_hash(n, seed)
    long_data = [_keccak(base + 3 * i + 2) for i, (n, _) in enumerate(sizes) if n >= 32]
    assert all(_page(harness, app, d) is not None for d in long_data)
    call("clear()")
    assert get("count()") == 0
    assert _page(harness, app, base) is None and _page(harness, app, base + 8) is None
    assert all(_page(harness, app, d) is None for d in long_data)

    # A two-word struct: one span in, one span out.
    kp = _key_fitting(3, 2)
    e = _keccak(kp, 3)
    call("setP(uint256,uint256,uint256)", kp, 21, 22)
    assert get("getP(uint256)", kp) == (21, 22) and _page(harness, app, e) == (e % 64, [21, 22])
    call("setP(uint256,uint256,uint256)", kp, 23, 24)
    assert get("getP(uint256)", kp) == (23, 24)
    # A span is stored whole: a zero member inside it stays a stored word; an all-zero span gives the words back.
    call("setP(uint256,uint256,uint256)", kp, 25, 0)
    assert get("getP(uint256)", kp) == (25, 0) and _page(harness, app, e) == (e % 64, [25, 0])
    call("setP(uint256,uint256,uint256)", kp, 0, 26)
    assert get("getP(uint256)", kp) == (0, 26) and _page(harness, app, e) == (e % 64, [0, 26])
    call("setP(uint256,uint256,uint256)", kp, 0, 0)
    assert get("getP(uint256)", kp) == (0, 0) and _page(harness, app, e) is None
    call("setP(uint256,uint256,uint256)", kp, 27, 28)
    call("delP(uint256)", kp)
    assert get("getP(uint256)", kp) == (0, 0) and _page(harness, app, e) is None

    # A gapped struct: the bytes head word sits between the two value words.
    kg = _key_fitting(4, 3)
    g = _keccak(kg, 4)
    gdata = _keccak(g + 1)
    call("setG(uint256,uint256,uint256,uint256,uint256)", kg, 31, 100, 6, 32)
    assert get("getG(uint256)", kg) == (31, 100, _pattern_hash(100, 6), 32)
    assert _page(harness, app, g) == (g % 64, [31, 2 * 100 + 1, 32])
    first = min(4, 64 - gdata % 64)
    assert _words(harness, app, gdata) == first and (first == 4 or _words(harness, app, gdata + first) == 4 - first)
    call("setG(uint256,uint256,uint256,uint256,uint256)", kg, 33, 5, 7, 34)
    assert get("getG(uint256)", kg) == (33, 5, _pattern_hash(5, 7), 34)
    assert _page(harness, app, gdata) is None and (first == 4 or _page(harness, app, gdata + first) is None)
    call("delG(uint256)", kg)
    assert get("getG(uint256)", kg) == (0, 0, _pattern_hash(0, 0), 0) and _page(harness, app, g) is None

    # A struct with a dynamic array between two words, read into memory.
    call("setH(uint256,uint256,uint256)", 41, 3, 42)
    assert get("getH()") == (41, 3, 6, 42)
    call("setH(uint256,uint256,uint256)", 43, 0, 44)
    assert get("getH()") == (43, 0, 0, 44)
