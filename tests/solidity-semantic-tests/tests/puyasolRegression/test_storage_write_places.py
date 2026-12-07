"""Index writes whose base is a storage place but not a solc lvalue.

The named layout pinned such a base as a value, so the write landed in a temporary copy: `bytes(ss)[0]
= "x"`, a mapping value through `bytes(...)`, `delete bytes(ss)[0]` and `(p = a2)[0] = 7` left storage
unchanged. They now write in place, as do a struct field through a conversion and an array returned by a call.
Expectations: legacy and via-IR solc 0.8.34.
"""
import pytest
from Crypto.Hash import keccak

from framework import as_int

SOURCE = "puyasolRegression/contracts/storage_write_places.sol"
MODES = [pytest.param({}, id="via-ir"), pytest.param({"via_yul_behavior": False}, id="legacy")]


def digest(data: bytes) -> bytes:
    return keccak.new(digest_bits=256, data=data).digest()


@pytest.mark.parametrize("mode", MODES)
@pytest.mark.parametrize("fn,expected", [
    ("viaConversion", b"xbc"), ("viaMappingValue", b"abz"), ("viaDelete", b"\x00bc"),
])
def test_bytes_conversion_writes_in_place(harness, mode, fn, expected):
    app = harness.deploy(harness.compile(SOURCE, **mode), "StorageWritePlaces", extra_funding_microalgos=4_000_000)
    assert bytes(harness.call(app, f"{fn}()").abi_return) == digest(expected)


@pytest.mark.parametrize("mode", MODES)
def test_rebinding_base_writes_the_new_target(harness, mode):
    app = harness.deploy(harness.compile(SOURCE, **mode), "StorageWritePlaces", extra_funding_microalgos=4_000_000)
    assert [as_int(v) for v in harness.call(app, "viaRebind()").abi_return] == [1, 7]


@pytest.mark.parametrize("source,name,sig,expected", [
    pytest.param("puyasolRegression/contracts/storage_write_struct_field.sol", "StorageWriteStructField",
                 "write()", digest(b"ayc"), id="struct-field"),
    pytest.param("puyasolRegression/contracts/storage_write_returned_row.sol", "StorageWriteReturnedRow",
                 "viaCall()", 5, id="returned-row"),
])
def test_non_lvalue_bases_write_in_place(harness, source, name, sig, expected):
    app = harness.deploy(harness.compile(source), name, extra_funding_microalgos=4_000_000)
    result = harness.call(app, sig).abi_return
    assert (bytes(result) if isinstance(expected, bytes) else as_int(result)) == expected
