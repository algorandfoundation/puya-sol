// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// `a <<= n` and `a >>= n` where the amount has another type than the target: narrow and wide targets, signed and
// unsigned, in locals, storage, transient storage, array elements, mapping values and struct members, with amounts
// below, at and past the width of the target and past 64 bits, as variables, literals and calls.
contract CompoundShiftAmounts {
    struct P { uint8 a; int16 b; uint64 c; }
    uint8 s8; int16 s16; uint64 s64; int64 i64; uint128 s128;
    uint8[] arr;
    mapping(uint256 => int32) map;
    P p;
    uint64 transient t64;
    uint256 calls;

    function amount(uint256 n) internal returns (uint256) { calls++; return n; }

    // locals: the amount is wider than the target
    function shl8(uint8 x, uint256 n) external pure returns (uint8) { x <<= n; return x; }
    function shr8s(int8 x, uint128 n) external pure returns (int8) { x >>= n; return x; }
    function shl32s(int32 x, uint128 n) external pure returns (int32) { x <<= n; return x; }
    function shr32s(int32 x, uint256 n) external pure returns (int32) { x >>= n; return x; }
    function shl64(uint64 x, uint256 n) external pure returns (uint64) { x <<= n; return x; }
    function shr64(uint64 x, uint72 n) external pure returns (uint64) { x >>= n; return x; }
    function shl64s(int64 x, uint256 n) external pure returns (int64) { x <<= n; return x; }
    function shr64s(int64 x, uint256 n) external pure returns (int64) { x >>= n; return x; }
    function shl128(uint128 x, uint256 n) external pure returns (uint128) { x <<= n; return x; }
    function shr128s(int128 x, uint256 n) external pure returns (int128) { x >>= n; return x; }
    // locals: the amount is narrower than the target
    function shl256by8(uint256 x, uint8 n) external pure returns (uint256) { x <<= n; return x; }
    function shr256sBy16(int256 x, uint16 n) external pure returns (int256) { x >>= n; return x; }
    function shl64by8(uint64 x, uint8 n) external pure returns (uint64) { x <<= n; return x; }
    // fixed bytes
    function shlB4(bytes4 x, uint256 n) external pure returns (bytes4) { x <<= n; return x; }
    function shrB32(bytes32 x, uint64 n) external pure returns (bytes32) { x >>= n; return x; }
    // literal amounts
    function literalAtWidth(uint64 x, int64 y) external pure returns (uint64 a, uint64 b, int64 c) {
        a = x; b = x; c = y;
        a <<= 64; b >>= 64; c >>= 64;
    }
    function literalPast64Bits(uint8 x, int8 y, uint64 z, bytes4 w) external pure returns (uint8, int8, uint64, bytes4) {
        x <<= 2**64; y >>= 2**64; z >>= 2**200; w <<= 2**64 + 1;
        return (x, y, z, w);
    }
    function literalSmall(uint8 x, int64 y) external pure returns (uint8, int64) { x <<= 3; y >>= 3; return (x, y); }
    // packed storage
    function stored(uint256 n) external returns (uint8, int16, uint64, int64, uint128) {
        s8 = 0x81; s16 = -0x4000; s64 = 2**63 + 1; i64 = -2**63; s128 = 2**127 + 1;
        s8 >>= n; s16 >>= n; s64 <<= n; i64 >>= n; s128 >>= n;
        return (s8, s16, s64, i64, s128);
    }
    // array element, mapping value, struct members
    function members(uint256 n) external returns (uint8, int32, uint8, int16, uint64) {
        if (arr.length == 0) arr.push();
        arr[0] = 0xff; map[5] = -2**31; p = P(0xf0, -1, 2**64 - 1);
        arr[0] <<= n; map[5] >>= n; p.a >>= n; p.b <<= n; p.c <<= n;
        return (arr[0], map[5], p.a, p.b, p.c);
    }
    function transientWord(uint256 n) external returns (uint64, uint64) {
        t64 = 2**64 - 1; t64 >>= n; uint64 right = t64;
        t64 = 2**64 - 1; t64 <<= n;
        return (right, t64);
    }
    // the amount runs once
    function amountOnce(uint8 x, uint256 n) external returns (uint8, uint256) {
        calls = 0; x <<= amount(n); s8 = 0xff; s8 >>= amount(n);
        return (x + s8 / 2, calls);
    }
}
