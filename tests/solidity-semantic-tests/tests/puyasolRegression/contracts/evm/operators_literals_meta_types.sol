// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// Number, string, hex, unicode and address literals; type(T).min, max and name; literal operands beside run-time
// operands; conditionals with mixed branch types; unary operators at the limits; increments; enums and user-defined
// value types; short circuits with side effects; mixed-width signed and unsigned arithmetic; shifts at and past 2^64.
contract OperatorsLiteralsMetaTypes {
    enum E { A, B, C }
    type U is uint64;
    uint256 public cnt;
    function lit1() external pure returns (uint256, uint256, uint256, uint256, uint256) { return (1e18, 1.5e3, 0x10, 1_000_000, 2**255 + (2**255 - 1)); }
    function lit2() external pure returns (uint256, uint256, uint256, uint256) { return (1 ether, 2 gwei, 3 days, 4 weeks + 5 hours + 6 minutes + 7 seconds + 1 wei); }
    function lit3() external pure returns (int256, int8, int256, uint256) { return (-1, -128, int256(-7) / 2, uint256(5) / 2 * 2); }
    function lit4() external pure returns (uint256, uint256, int256) { return (5 / 2 * 2, (1/3)*3, -(2**255)); }
    function lit5() external pure returns (bytes4, bytes32, bytes1, bytes2) { return (0x12345678, "abc", 0xff, hex"1234"); }
    function lit6() external pure returns (string memory, bytes memory, string memory) { return ("a\nb\x41\xc3\xa9\u00e9", hex"00ff_10", unicode"héllo 😀"); }
    function lit7() external pure returns (address, address payable, uint160) { return (0x5B38Da6a701c568545dCfcB03FcB875f56beddC4, payable(0xAb8483F64d9C6d1EcF9b849Ae677dD3315835cb2), uint160(0x5B38Da6a701c568545dCfcB03FcB875f56beddC4)); }
    function lit8() external pure returns (bool, bool, uint8, int16) { return (true, false, type(uint8).max, type(int16).min); }
    function meta() external pure returns (uint256, int256, int256, uint256, uint8, uint8) { return (type(uint256).max, type(int256).min, type(int256).max, type(uint128).max, uint8(type(E).max), uint8(type(E).min)); }
    function metaName() external pure returns (string memory) { return type(OperatorsLiteralsMetaTypes).name; }
    function shl1(uint8 x) external pure returns (uint256) { return 1 << x; }
    function exp2(uint8 x) external pure returns (uint256) { return 2 ** x; }
    function exp10(uint256 x) external pure returns (uint256) { return 10 ** x; }
    function shrLit(uint256 x) external pure returns (uint256) { return 0x100 >> x; }
    function negLitShift(uint256 x) external pure returns (int256) { return -1 >> x; }
    function litCmp(uint8 x) external pure returns (bool, bool) { return (x < 300 - 100, 255 == x); }
    function condLit(bool c, uint8 x) external pure returns (uint256, int256) { return (c ? 1 : x, c ? -1 : int8(2)); }
    function condStr(bool c) external pure returns (string memory, bytes memory) { return (c ? "abc" : "de", c ? bytes("x") : bytes("yz")); }
    function condBytesN(bool c) external pure returns (bytes4) { return c ? bytes4(0x12345678) : bytes4(0); }
    function unary(int8 a, uint8 b, bool c, bytes2 d) external pure returns (int8, uint8, bool, bytes2, int256) { return (-a, ~b, !c, ~d, -int256(a)); }
    function uncheckedNeg(int8 a) external pure returns (int8) { unchecked { return -a; } }
    function incdec(uint8 a) external pure returns (uint8, uint8, uint8, uint8, uint8) { uint8 b = a++; uint8 c = ++a; uint8 d = a--; uint8 e = --a; return (a, b, c, d, e); }
    function en(uint8 v) external pure returns (E, uint8, bool) { E e = E(v); return (e, uint8(e), e == E.C); }
    function enCmp(E a, E b) external pure returns (bool, bool, bool) { return (a < b, a == b, a >= b); }
    function udvt(uint64 v) external pure returns (uint64, bool) { U u = U.wrap(v); return (U.unwrap(u) + 1, U.unwrap(u) == v); }
    function bidx(bytes4 b, uint256 i) external pure returns (bytes1, uint256) { return (b[i], b.length); }
    function bump() internal returns (bool) { cnt++; return true; }
    function sc(bool a) external returns (bool, bool, uint256) { bool r1 = a && bump(); bool r2 = a || bump(); return (r1, r2, cnt); }
    function scDiv(uint256 a, uint256 b) external pure returns (bool) { return b != 0 && a / b > 1; }
    function cmp(int8 a, int16 b, uint8 c, uint256 d) external pure returns (bool, bool, bool, bool) { return (a < b, a == b, c < d, c == d); }
    function mixArith(uint8 a, uint16 b, int8 c, int32 d) external pure returns (uint16, int32, uint256) { return (a + b, c * d, uint256(a) * b); }
    function bitops(uint8 a, uint8 b, int8 c) external pure returns (uint8, uint8, uint8, int8, int8) { return (a & b, a | b, a ^ b, c >> 1, c << 1); }
    function divmod(int8 a, int8 b) external pure returns (int8, int8) { return (a / b, a % b); }
    function expSigned(int8 a, uint8 b) external pure returns (int8) { return a ** b; }
    function shlBig(uint8 x, uint256 y) external pure returns (uint8, uint8) { uint8 z = x; z <<= y; return (x << y, z); }
    function shrSigned(int8 x, uint256 y) external pure returns (int8, int8) { int8 z = x; z >>= y; return (x >> y, z); }
    function bytesOps(bytes4 a, bytes4 b, uint256 n) external pure returns (bytes4, bytes4, bytes4, bytes4, bytes4, bool, bool) { bytes4 c = a; c |= b; c <<= 8; bytes4 d = a; d &= 0xff00ff00; return (a & b, a ^ b, a << n, a >> n, c ^ d, a < b, a == b); }
}
