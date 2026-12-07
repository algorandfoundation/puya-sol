// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// Checked and unchecked division, modulo and shifts on int8, int64, int128 and int256 at their limits, with variable
// and constant operands.
contract SignedDivisionShiftEdges {
    function div_int8(int8 a, int8 b) external pure returns (int8) { return a / b; }
    function mod_int8(int8 a, int8 b) external pure returns (int8) { return a % b; }
    function udiv_int8(int8 a, int8 b) external pure returns (int8) { unchecked { return a / b; } }
    function umod_int8(int8 a, int8 b) external pure returns (int8) { unchecked { return a % b; } }
    function divc_int8(int8 a) external pure returns (int8) { return a / 3; }
    function divm1_int8(int8 a) external pure returns (int8) { return a / -1; }
    function modc_int8(int8 a) external pure returns (int8) { return a % 3; }
    function cdiv_int8(int8 a) external pure returns (int8) { return 100 / a; }
    function sar_int8(int8 a, uint256 b) external pure returns (int8) { return a >> b; }
    function sarc_int8(int8 a) external pure returns (int8) { return a >> 3; }
    function shl_int8(int8 a, uint256 b) external pure returns (int8) { return a << b; }
    function shlc_int8(int8 a) external pure returns (int8) { return a << 8; }
    function div_int64(int64 a, int64 b) external pure returns (int64) { return a / b; }
    function mod_int64(int64 a, int64 b) external pure returns (int64) { return a % b; }
    function udiv_int64(int64 a, int64 b) external pure returns (int64) { unchecked { return a / b; } }
    function umod_int64(int64 a, int64 b) external pure returns (int64) { unchecked { return a % b; } }
    function divc_int64(int64 a) external pure returns (int64) { return a / 3; }
    function divm1_int64(int64 a) external pure returns (int64) { return a / -1; }
    function modc_int64(int64 a) external pure returns (int64) { return a % 3; }
    function cdiv_int64(int64 a) external pure returns (int64) { return 100 / a; }
    function sar_int64(int64 a, uint256 b) external pure returns (int64) { return a >> b; }
    function sarc_int64(int64 a) external pure returns (int64) { return a >> 3; }
    function shl_int64(int64 a, uint256 b) external pure returns (int64) { return a << b; }
    function shlc_int64(int64 a) external pure returns (int64) { return a << 8; }
    function div_int128(int128 a, int128 b) external pure returns (int128) { return a / b; }
    function mod_int128(int128 a, int128 b) external pure returns (int128) { return a % b; }
    function udiv_int128(int128 a, int128 b) external pure returns (int128) { unchecked { return a / b; } }
    function umod_int128(int128 a, int128 b) external pure returns (int128) { unchecked { return a % b; } }
    function divc_int128(int128 a) external pure returns (int128) { return a / 3; }
    function divm1_int128(int128 a) external pure returns (int128) { return a / -1; }
    function modc_int128(int128 a) external pure returns (int128) { return a % 3; }
    function cdiv_int128(int128 a) external pure returns (int128) { return 100 / a; }
    function sar_int128(int128 a, uint256 b) external pure returns (int128) { return a >> b; }
    function sarc_int128(int128 a) external pure returns (int128) { return a >> 3; }
    function shl_int128(int128 a, uint256 b) external pure returns (int128) { return a << b; }
    function shlc_int128(int128 a) external pure returns (int128) { return a << 8; }
    function div_int256(int256 a, int256 b) external pure returns (int256) { return a / b; }
    function mod_int256(int256 a, int256 b) external pure returns (int256) { return a % b; }
    function udiv_int256(int256 a, int256 b) external pure returns (int256) { unchecked { return a / b; } }
    function umod_int256(int256 a, int256 b) external pure returns (int256) { unchecked { return a % b; } }
    function divc_int256(int256 a) external pure returns (int256) { return a / 3; }
    function divm1_int256(int256 a) external pure returns (int256) { return a / -1; }
    function modc_int256(int256 a) external pure returns (int256) { return a % 3; }
    function cdiv_int256(int256 a) external pure returns (int256) { return 100 / a; }
    function sar_int256(int256 a, uint256 b) external pure returns (int256) { return a >> b; }
    function sarc_int256(int256 a) external pure returns (int256) { return a >> 3; }
    function shl_int256(int256 a, uint256 b) external pure returns (int256) { return a << b; }
    function shlc_int256(int256 a) external pure returns (int256) { return a << 8; }
}
