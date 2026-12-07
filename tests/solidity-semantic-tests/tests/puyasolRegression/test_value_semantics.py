"""Value builders and types: unchecked intN.min / -1 wraps at every width, signed and unsigned
shifts, unchecked width wraps, signed widening, bytesN literal operands, address/contract ordering and
function-pointer equality. Expectations: solc 0.8.37 on the EVM, legacy and via-IR (identical)."""
from framework import as_int, as_signed_int

FIXTURE = "puyasolRegression/contracts/value_semantics.sol"


def signed(result):
    return [as_signed_int(v) for v in result.abi_return]


def test_unchecked_signed_division_overflow_wraps(harness, via_ir):
    app = harness.compile_and_deploy(FIXTURE, "EbSignedDivWrap", via_yul_behavior=via_ir)
    cases = [("d8(int8,int8)", [(-128, -1, -128), (-7, 2, -3), (7, -2, -3)]),
             ("d40(int40,int40)", [(-2**39, -1, -2**39), (-7, 2, -3)]),
             ("d64(int64,int64)", [(-2**63, -1, -2**63), (-7, 2, -3)]),
             ("d128(int128,int128)", [(-2**127, -1, -2**127), (-7, 2, -3)]),
             ("d200(int200,int200)", [(-2**199, -1, -2**199), (5, -3, -1)]),
             ("c128(int128,int128)", [(-2**127, -1, -2**127), (-9, 4, -2)])]
    for method, rows in cases:
        for a, b, expected in rows:
            assert as_signed_int(harness.call(app, method, a, b).abi_return) == expected, (method, a, b)


def test_signed_and_unsigned_shifts(harness, via_ir):
    app = harness.compile_and_deploy(FIXTURE, "EbShifts", via_yul_behavior=via_ir)
    method = "signed(int16,int24,int256,uint8)"
    assert signed(harness.call(app, method, -3, -100, -12345, 33)) == [-48, -13, -3160320, -25769803776, -1]
    assert signed(harness.call(app, method, 0x1234, 0x7fffff, 2**250 + 5, 7)) == [
        9024, 1048575, 1280, 596480, (2**250 + 5) >> 16]
    f = bytes.fromhex("80" + "11" * 30 + "ff")
    result = harness.call(app, "unsigned(uint128,uint256,bytes32,uint40)", 2**127 + 0x1234, 2**255 + 0xabcdef, f, 2**39 + 7)
    assert [as_int(v) for v in result.abi_return] == [
        0x12340000, (2**255 + 0xabcdef) >> 16, int.from_bytes(f[1:] + b"\x00", "big"), 0x700]


def test_unchecked_width_wraps_and_signed_widening(harness, via_ir):
    app = harness.compile_and_deploy(FIXTURE, "EbWrap", via_yul_behavior=via_ir)
    pow_ = "pow(uint8,uint8,uint32,uint32)"
    assert [as_int(v) for v in harness.call(app, pow_, 3, 7, 7, 13).abi_return] == [139, 7**13 % 2**32]
    assert [as_int(v) for v in harness.call(app, pow_, 2, 9, 65536, 3).abi_return] == [0, 0]
    result = harness.call(app, "arith(uint8,uint8,uint40,uint40,uint128,uint128)",
                          3, 5, 2**39, 3, 2**127, 2**127 + 5).abi_return
    assert [as_int(v) for v in result] == [254, 2**39, 2**127, 2**128 - 5]
    widen = "widen(int128,int64,int72)"
    for row in ((-2**127, -1, -2**71), (2**127 - 1, 2**63 - 1, 5)):
        assert signed(harness.call(app, widen, *row)) == list(row)


def test_bytes_literal_operands_ordering_and_function_equality(harness, via_ir):
    app = harness.compile_and_deploy(FIXTURE, "EbOperands", via_yul_behavior=via_ir)
    literals = "literals(bytes1,bytes4,bytes32)"
    result = harness.call(app, literals, b"\xaa", bytes.fromhex("12345678"), bytes(32)).abi_return
    assert result[:4] == [True, True, False, False]
    assert [as_int(v) for v in result[4:]] == [0xa0, 0x1d3b5977, 0xab]
    result = harness.call(app, literals, b"\x7f", bytes.fromhex("87654321"), bytes(31) + b"\x01").abi_return
    assert result[:4] == [False, False, True, True]
    assert [as_int(v) for v in result[4:]] == [0x70, 0x886a4c2e, 0x7f]
    assert as_int(harness.call(app, "shiftLiteral(bytes4)", bytes.fromhex("12345678")).abi_return) == 0x03456780
    one, two = bytes(31) + b"\x01", bytes(31) + b"\x02"
    assert harness.call(app, "order(address,address)", one, two).abi_return == [True, False, True, True]
    assert harness.call(app, "order(address,address)", two, one).abi_return == [False, True, True, True]
    assert harness.call(app, "functions(bool)", True).abi_return == [True, True, True]
    assert harness.call(app, "functions(bool)", False).abi_return == [False, False, False]
