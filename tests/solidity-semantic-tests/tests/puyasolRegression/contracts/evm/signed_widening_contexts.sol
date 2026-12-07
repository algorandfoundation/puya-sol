// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// Implicit signed widening in every conversion context, compound assignments with a wider right operand, and enum
// conversions.
contract SignedWideningContexts {
    enum E { A, B, C }
    struct S { int256 w; uint256 u; }
    int256 sw; int8 s8; uint8 u8s; int64 s64; bytes4 b4s; uint256 u256s; int128 s128;

    // ---- implicit signed widening in every conversion context
    function ret(int8 a) external pure returns (int256) { return a; }
    function ret64(int64 a) external pure returns (int128) { return a; }
    function ret128(int128 a) external pure returns (int256) { return a; }
    function init(int8 a) external pure returns (int256) { int256 x = a; return x; }
    function assign(int8 a) external pure returns (int256 x) { x = 5; x = a; }
    function tern(bool c, int8 a, int256 b) external pure returns (int256) { return c ? a : b; }
    function tern2(bool c, int8 a) external pure returns (int256) { return c ? a : int256(7); }
    function tern3(bool c, int8 a, int16 b) external pure returns (int16) { return c ? a : b; }
    function tern5(bool c) external pure returns (int256) { return c ? int8(1) : -1; }
    function tern6(bool c, int8 a) external pure returns (int256 r) { r = c ? a : -128; }
    function idw(int256 x) internal pure returns (int256) { return x; }
    function arg(int8 a) external pure returns (int256) { return idw(a); }
    function arg2(int8 a, int64 b) external pure returns (int256) { return idw(a) + idw(b); }
    function tup(int8 a, int16 b) external pure returns (int256 x, int64 y) { (x, y) = (a, b); }
    function two(int8 a, uint8 b) internal pure returns (int8, uint8) { return (a, b); }
    function tup2(int8 a, uint8 b) external pure returns (int256 x, uint256 y) { (x, y) = two(a, b); }
    function tup3(int8 a, uint8 b) external pure returns (int256, uint256) { return two(a, b); }
    function arr(int8 a, int16 b) external pure returns (int256) { int16[2] memory t = [a, b]; return int256(t[0]) + t[1]; }
    function structc(int8 a, uint8 b) external pure returns (int256, uint256) { S memory s = S(a, b); return (s.w, s.u); }
    function structn(int8 a, uint8 b) external pure returns (int256, uint256) { S memory s = S({u: b, w: a}); return (s.w, s.u); }
    function sstore(int8 a) external returns (int256) { sw = a; return sw; }
    function sstore2(int8 a) external returns (int128) { s128 = a; s128 += a; return s128; }
    function cmpmix(int8 a, int256 b) external pure returns (bool, bool, bool) { return (a < b, a == b, b >= a); }
    function addmix(int8 a, int256 b) external pure returns (int256) { return a + b; }
    function mulmix(int64 a, int128 b) external pure returns (int128) { return a * b; }
    function divmix(int256 a, int8 b) external pure returns (int256) { return a / b; }
    function modmix(int8 a, int256 b) external pure returns (int256) { return a % b; }
    function andmix(int8 a, int256 b) external pure returns (int256) { return a & b; }
    function ormix(int8 a, int64 b) external pure returns (int64) { return a | b; }
    function xormix(int16 a, int256 b) external pure returns (int256) { return a ^ b; }
    function enc(int8 a, int64 b) external pure returns (bytes32) { return keccak256(abi.encode(a, b, int256(a))); }
    function encp(int8 a, int64 b) external pure returns (bytes memory) { return abi.encodePacked(a, b, int16(a)); }
    // ---- compound assignments with a wider right operand
    function cshl(uint8 x, uint256 n) external pure returns (uint8) { x <<= n; return x; }
    function cshr(uint8 x, uint256 n) external pure returns (uint8) { x >>= n; return x; }
    function cshls(int8 x, uint256 n) external pure returns (int8) { x <<= n; return x; }
    function cshrs(int8 x, uint256 n) external pure returns (int8) { x >>= n; return x; }
    function cshrst(uint256 n) external returns (int8) { s8 = -128; s8 >>= n; return s8; }
    function cshlst(uint256 n) external returns (uint8) { u8s = 255; u8s <<= n; return u8s; }
    function cshlb(uint256 n) external returns (bytes4) { b4s = 0x80000001; b4s <<= n; return b4s; }
    function cshrb(uint256 n) external returns (bytes4) { b4s = 0x80000001; b4s >>= n; return b4s; }
    function cadd(uint8 x) external pure returns (uint8) { x += 200; return x; }
    function cmul(int8 x) external pure returns (int8) { x *= int8(-1); return x; }
    function csub(int8 x) external pure returns (int8) { x -= 1; return x; }
    function cdiv(int8 x) external pure returns (int8) { x /= int8(-1); return x; }
    function cmod(int64 x, int64 y) external pure returns (int64) { x %= y; return x; }
    function cand(int8 x) external pure returns (int8) { x &= 0x0f; return x; }
    function cor(bytes4 b) external pure returns (bytes4) { b |= 0x0000ffff; b ^= bytes4(uint32(0xf0)); return b; }
    // ---- enums
    function e1(uint256 x) external pure returns (E) { return E(x); }
    function e2(E e) external pure returns (uint8, uint256, int8) { return (uint8(e), uint256(e), int8(uint8(e))); }
    function e3(E a, E b) external pure returns (bool, bool, bool) { return (a < b, a == b, a >= b); }
    function e4(uint8 x) external pure returns (E) { E e = E(x); return e; }
    function e5() external pure returns (E, E, uint8) { return (type(E).min, type(E).max, uint8(type(E).max)); }
}
