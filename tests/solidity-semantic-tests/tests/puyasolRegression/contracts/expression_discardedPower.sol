// SPDX-License-Identifier: MIT
pragma solidity ^0.8.34;

// Checked powers whose value is unused must still panic on overflow.
contract ExpressionDiscardedPower {
    function pow64(uint64 a, uint64 b) external pure returns (uint64) {
        a ** b;
        return 7;
    }
    function local64(uint64 a, uint64 b) external pure returns (uint64) {
        uint64 unused = a ** b;
        return 7;
    }
    function pow32(uint32 a, uint32 b) external pure returns (uint64) {
        a ** b;
        return 7;
    }
    function pow8(uint8 a, uint8 b) external pure returns (uint64) {
        a ** b;
        return 7;
    }
    function pow256(uint256 a, uint256 b) external pure returns (uint64) {
        a ** b;
        return 7;
    }
    function wrapped64(uint64 a, uint64 b) external pure returns (uint64) {
        unchecked { a ** b; }
        return 7;
    }
    function used64(uint64 a, uint64 b) external pure returns (uint64) {
        return a ** b;
    }
    function untaken(bool c, uint64 a, uint64 b) external pure returns (uint64) {
        return c ? a ** b : 7;
    }
}
