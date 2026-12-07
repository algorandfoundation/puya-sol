// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// Checked arithmetic on integers of 64 bits or less in modifier arguments, loop conditions and conditional operands;
// fixed-bytes conversions; addmod, mulmod, exponentiation and constant shift amounts at and past the width of the
// type.
contract NarrowArithmeticContexts {
    uint8 s8;
    modifier pos(uint64 v) { require(v > 0, "zero"); _; }
    modifier keep(uint8 v) { _; s8 = v; }
    // ---- checked <=64-bit arithmetic (hoisted pin + assert) in modifier arguments
    function m1(uint64 a, uint64 b) external pos(a - b) returns (uint64) { return a - b; }
    function m2(uint64 a, uint64 b) external pos(a / b) returns (uint64) { return a; }
    function m3(uint8 a, uint8 b) external keep(a + b) returns (uint8) { return s8; }
    function m4(uint8 a, uint8 b) external pos(uint64(a) * b) returns (uint64) { return uint64(a) * b; }
    function m5(uint8 a, uint64 e) external pos(uint64(a) ** e) returns (uint64) { return 1; }
    function m6(int8 a, int8 b) external pos(uint64(uint8(a / b))) returns (int8) { return a % b; }
    // ---- loop conditions and post-expressions
    function w1(uint8 n) external pure returns (uint256 acc) { uint8 i = 0; while (i + 1 <= n) { acc += i; i += 1; } }
    function w2(uint8 n) external pure returns (uint256 acc) { for (uint8 i = n; i - 1 > 0; i -= 1) { acc += i; } }
    function w3(uint64 a, uint64 b) external pure returns (uint64 c) { do { c += 1; a -= 1; } while (a / b > 0); }
    function w4(int8 n) external pure returns (int256 acc) { for (int8 i = n; i * 2 < 100; i++) { acc += i; if (acc > 50) break; } }
    function w5(uint8 n) external pure returns (uint256 acc) { for (uint8 i = 0; i < n; i = i * 2 + 1) { acc += i; } }
    // ---- conditional operands
    function r1(uint64 a, uint64 b) external pure returns (uint64) { require(a - b > 1, "small"); return a - b; }
    function r2(uint8 a, uint8 b, bool c) external pure returns (uint8) { return c ? a + b : a - b; }
    function r3(uint64 a, uint64 b) external pure returns (bool) { return b != 0 && a / b > 2; }
    function r4(uint64 a, uint64 b) external pure returns (bool) { return b == 0 || a % b == 1; }
    function r5(int8 a, int8 b, bool c) external pure returns (int8) { return c ? a * b : a / b; }
    function r6(int64 a, uint8 e, bool c) external pure returns (int64) { return c ? a ** e : -a; }
    function r7(int8 a, uint8 e) external pure returns (bool) { return a != 0 && a ** e > 0; }
    function r8(uint8 a, uint8 b) external pure returns (uint8 x, uint8 y) { (x, y) = (a + b, a - b); }
    // ---- fixed bytes conversions
    function b32(bytes memory b) external pure returns (bytes32) { return bytes32(b); }
    function b4c(bytes calldata b) external pure returns (bytes4) { return bytes4(b); }
    function b4s(bytes calldata b) external pure returns (bytes4) { return bytes4(b[1:5]); }
    function b8to16(bytes8 b) external pure returns (bytes16) { return bytes16(b); }
    function b16to8(bytes16 b) external pure returns (bytes8) { return bytes8(b); }
    function u2b(uint32 x) external pure returns (bytes4, bytes32, bytes1) { return (bytes4(x), bytes32(uint256(x)), bytes1(uint8(x))); }
    function b2u(bytes4 b, bytes32 w, bytes1 c) external pure returns (uint32, uint256, uint8, uint64) { return (uint32(b), uint256(w), uint8(c), uint64(bytes8(w))); }
    function a2(address a) external pure returns (uint160, bytes20, address, address) { return (uint160(a), bytes20(a), address(bytes20(a)), address(uint160(uint256(uint160(a)) + 1))); }
    function bsh(bytes4 b, uint8 n) external pure returns (bytes4, bytes4) { return (b << n, b >> n); }
    function bcmp(bytes2 a, bytes4 b) external pure returns (bool, bool, bool) { return (a == b, a < b, (bytes4(a) | b) == b); }
    function bnot(bytes3 b) external pure returns (bytes3) { return ~b; }
    function blit(bytes2 b) external pure returns (bool, bool, bytes2) { return (b == 0x1234, b != 0x1234, b & 0x0ff0); }
    // ---- addmod / mulmod
    function am(uint256 a, uint256 b, uint256 m) external pure returns (uint256) { return addmod(a, b, m); }
    function mm(uint256 a, uint256 b, uint256 m) external pure returns (uint256) { return mulmod(a, b, m); }
    function am8(uint8 a, uint8 b, uint8 m) external pure returns (uint256) { return addmod(a, b, m); }
    // ---- exponentiation
    function p1(uint256 e) external pure returns (uint256) { return 2 ** e; }
    function p2(uint256 e) external pure returns (int256) { return (-2) ** e; }
    function p3(uint8 b, uint256 e) external pure returns (uint8) { return b ** e; }
    function p4(int8 b, uint256 e) external pure returns (int8) { return b ** e; }
    function p5(int8 b, uint8 e) external pure returns (int8) { unchecked { return b ** e; } }
    function p6(uint64 b, uint64 e) external pure returns (uint64) { unchecked { return b ** e; } }
    function p7(int64 b, uint64 e) external pure returns (int64) { return b ** e; }
    function p8(uint256 b, uint256 e) external pure returns (uint256) { unchecked { return b ** e; } }
    function p9(int256 b, uint256 e) external pure returns (int256) { return b ** e; }
    function p10(uint64 b, uint8 e) external pure returns (uint64) { return b ** e; }
    // ---- constant shift amounts at and past the carrier width
    function sc(uint64 x) external pure returns (uint64, uint64, uint32, uint64) { return (x << 64, x >> 70, uint32(x) << 33, x << 63); }
}
