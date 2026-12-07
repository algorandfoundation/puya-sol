// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

contract FixedBytesLiterals {
    function mask(bytes32 x) external pure returns (bytes32) {
        return x & hex"000000000000000000000000ffffffffffffffffffffffffffffffffffffffff";
    }
    function literalLeft(bytes32 x) external pure returns (bytes32) {
        return bytes32(hex"ffffffffffffffffffffffff0000000000000000000000000000000000000000") ^ x;
    }
    function shortLiterals(bytes4 x) external pure returns (bytes4, bytes4, bytes4, bool, bool) {
        return (x & hex"ff", x | hex"aa", x ^ "ab", x == hex"ff", x > hex"ff");
    }
    function compound(bytes4 x) external pure returns (bytes4) {
        x |= hex"01";
        x ^= hex"0203";
        x &= hex"ffff";
        return x;
    }
    function element(bytes memory x) external pure returns (bytes memory) {
        x[0] |= hex"01";
        x[0] ^= hex"02";
        x[0] &= hex"7f";
        return x;
    }
}
