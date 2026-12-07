// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// Signed and narrow integers, enums and booleans as arguments and results of ARC-4 methods.
contract SignedArgumentsArc4 {
    enum E { A, B, C }
    function i8(int8 a) external pure returns (int8) { return a; }
    function i64(int64 a) external pure returns (int64) { return a; }
    function i128(int128 a) external pure returns (int128) { return a; }
    function i256(int256 a) external pure returns (int256) { return a; }
    function u8(uint8 a) external pure returns (uint8) { return a; }
    function u32(uint32 a) external pure returns (uint32) { return a; }
    function u64(uint64 a) external pure returns (uint64) { return a; }
    function u128(uint128 a) external pure returns (uint128) { return a; }
    function en(E e) external pure returns (E) { return e; }
    function mix(int8 a, uint8 b, int128 c, bool d, E e) external pure returns (int8, uint8, int128, bool, E) { return (a, b, c, d, e); }
    function neg8(int8 a) external pure returns (int8) { return -a; }
    function widen(int8 a) external pure returns (int64 x, int128 y, int256 z) { x = a; y = a; z = a; }
    function narrow(int256 a) external pure returns (int8 x, int64 y, uint8 z, uint64 w) { x = int8(a); y = int64(a); z = uint8(uint256(a)); w = uint64(uint256(a)); }
}
