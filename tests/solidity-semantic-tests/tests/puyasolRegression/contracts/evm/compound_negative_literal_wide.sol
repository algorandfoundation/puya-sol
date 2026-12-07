// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// Compound assignments whose right side is a negative literal, on int128 and int256.
contract CompoundNegativeLiteralWide {
    function add_int128(int128 x) external pure returns (int128) { x += -3; return x; }
    function sub_int128(int128 x) external pure returns (int128) { x -= -3; return x; }
    function mul_int128(int128 x) external pure returns (int128) { x *= -3; return x; }
    function div_int128(int128 x) external pure returns (int128) { x /= -3; return x; }
    function mod_int128(int128 x) external pure returns (int128) { x %= -3; return x; }
    function and_int128(int128 x) external pure returns (int128) { x &= -3; return x; }
    function or_int128(int128 x) external pure returns (int128) { x |= -3; return x; }
    function xor_int128(int128 x) external pure returns (int128) { x ^= -3; return x; }
    function ineg_int128(int128 x) external pure returns (int128) { x *= -1; return x; }
    function dneg_int128(int128 x) external pure returns (int128) { x /= -1; return x; }
    function add_int256(int256 x) external pure returns (int256) { x += -3; return x; }
    function sub_int256(int256 x) external pure returns (int256) { x -= -3; return x; }
    function mul_int256(int256 x) external pure returns (int256) { x *= -3; return x; }
    function div_int256(int256 x) external pure returns (int256) { x /= -3; return x; }
    function mod_int256(int256 x) external pure returns (int256) { x %= -3; return x; }
    function and_int256(int256 x) external pure returns (int256) { x &= -3; return x; }
    function or_int256(int256 x) external pure returns (int256) { x |= -3; return x; }
    function xor_int256(int256 x) external pure returns (int256) { x ^= -3; return x; }
    function ineg_int256(int256 x) external pure returns (int256) { x *= -1; return x; }
    function dneg_int256(int256 x) external pure returns (int256) { x /= -1; return x; }
    function mul_int64(int64 x) external pure returns (int64) { x *= -3; return x; }
}
