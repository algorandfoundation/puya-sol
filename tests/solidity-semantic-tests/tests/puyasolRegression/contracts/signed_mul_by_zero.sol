// SPDX-License-Identifier: MIT
pragma solidity ^0.8.24;

// A checked signed multiplication of two variables, at the widths the overflow check is built for.
contract SignedMulByZero {
    function mul8(int8 a, int8 b) external pure returns (int8) { return a * b; }
    function mul64(int64 a, int64 b) external pure returns (int64) { return a * b; }
    function mul128(int128 a, int128 b) external pure returns (int128) { return a * b; }
    function mul256(int256 a, int256 b) external pure returns (int256) { return a * b; }
}
