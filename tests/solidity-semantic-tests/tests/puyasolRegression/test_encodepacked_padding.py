"""encodePacked / bytesN padding-and-width regression family.

Fixed arrays of 1-7-byte elements hit an extract(8-N, N) truncation
     written for 8-byte itob inputs → runtime revert.
bytesN array elements were LEFT-padded to the 32-byte word; EVM pads
     fixed bytes on the RIGHT — silent keccak divergence.
mixed-width bytesN compares/bitwise padded only CONSTANT operands, but
     solc legally widens bytesM→bytesN (right-padded).
bool[] ARC-4 bodies are BIT-packed; packed encoding emitted the raw
     bits instead of one 0/1 word per element.

Expected values are the EVM ABI-spec encodings, computed by hand.
"""

from framework import as_bytes, lpad


def _rpad(b: bytes) -> bytes:
    return b + bytes(32 - len(b))


def test_encodepacked_padding_family(harness):
    app = harness.compile_and_deploy(
        "puyasolRegression/contracts/encodepacked_padding.sol")

    # mixed-width compares and bitwise.
    eq, lt, gte = harness.call(app, "cmpMixed()").abi_return
    assert (eq, lt, gte) == (True, True, False)
    assert bytes(harness.call(app, "bandMixed()").abi_return) == bytes.fromhex("61620000")

    # Fixed uint32[3] → three left-padded words.
    got = as_bytes(harness.call(app, "packedFixedU32()").abi_return)
    assert got == lpad(1) + lpad(2) + lpad(3)

    # bytes8 elements pad RIGHT, fixed and dynamic arrays alike.
    b8 = bytes.fromhex("0102030405060708")
    b8b = bytes.fromhex("1112131415161718")
    assert as_bytes(harness.call(app, "packedFixedBytes8()").abi_return) \
        == _rpad(b8) + _rpad(b8b)
    assert as_bytes(harness.call(app, "packedDynBytes8()").abi_return) \
        == _rpad(b8) + _rpad(b8b)

    # bool arrays → one 0/1 word per element.
    assert as_bytes(harness.call(app, "packedDynBool()").abi_return) \
        == lpad(1) + lpad(0) + lpad(1)
    assert as_bytes(harness.call(app, "packedFixedBool()").abi_return) \
        == lpad(1) + lpad(0)

    # Regression guards: scalar widths and signed sign-extension unchanged.
    assert as_bytes(harness.call(app, "packedScalars()").abi_return) \
        == bytes.fromhex("01020304") + b8b + bytes.fromhex("01")
    assert as_bytes(harness.call(app, "packedSignedArray()").abi_return) \
        == (-2 % 2**256).to_bytes(32, "big") + lpad(3)
