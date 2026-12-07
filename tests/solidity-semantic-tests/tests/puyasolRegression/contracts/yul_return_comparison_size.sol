// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

/// A Yul `return` whose size is a comparison: one byte or none.
contract YulReturnComparisonSize {
    function oneByteWhenLess(uint256 a, uint256 b) external pure returns (bytes memory) {
        assembly {
            mstore8(0, 0xab)
            return(0, lt(a, b))
        }
    }

    function oneByteWhenZero(uint256 a) external pure returns (bytes memory) {
        assembly {
            mstore8(0, 0xcd)
            return(0, iszero(a))
        }
    }
}
