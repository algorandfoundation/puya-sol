"""Tests for the specialFunctions category."""
from Crypto.Hash import keccak

from framework import as_int


def test_abi_encode_with_signature_from_string(harness):
    app = harness.compile_and_deploy("specialFunctions/contracts/abi_encode_with_signature_from_string.sol")
    # f() -> 0x40, 0xa0, 0x24, -813742827273327954027712588510533233455028711326166692885570228492575965184, 26959946667150639794667015087019630673637144422540572481103610249216, 0x24, -813742827273327954027712588510533233455028711326166692885570228492575965184, 26959946667150639794667015087019630673637144422540572481103610249216
    r = harness.call(app, "f()")
    expected = keccak.new(digest_bits=256, data=b"my_signature").digest()[:4] + (1).to_bytes(32, "big")
    assert [bytes(x) for x in r.abi_return] == [expected, expected]

def test_abi_functions_member_access(harness):
    app = harness.compile_and_deploy("specialFunctions/contracts/abi_functions_member_access.sol")
    # f() ->
    harness.call(app, "f()")
    # (void return — call succeeding is the assertion)

def test_keccak256_optimized(harness):
    app = harness.compile_and_deploy("specialFunctions/contracts/keccak256_optimized.sol")
    # short() -> true
    r = harness.call(app, "short()")
    assert bool(as_int(r.abi_return)) is True
    # long() -> true, true
    r = harness.call(app, "long()")
    assert tuple(bool(b) for b in r.abi_return) == (True, True)
