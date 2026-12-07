// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

/// Constant calldataload inside the static head reads the blob directly; past it, zero padding.
contract CalldataHeadLoad {
    function head(uint256 a, uint256 b) external pure returns (uint256 x, uint256 y, uint256 z) {
        assembly {
            x := calldataload(4)
            y := calldataload(0x24)
            z := calldataload(0x44)
        }
    }
    function misaligned(uint256 a, uint256 b) external pure returns (uint256 x) {
        assembly { x := calldataload(0x14) }
    }
}
