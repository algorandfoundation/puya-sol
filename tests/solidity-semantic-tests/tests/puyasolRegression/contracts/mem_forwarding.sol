// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

/// Constant-offset mstore -> mload forwarding, with eviction by overlapping writes.
contract MemForwarding {
    function same(uint256 a, uint256 b) external pure returns (uint256 r, uint256 s) {
        assembly {
            mstore(0x00, a)
            mstore(0x20, b)
            r := mload(0x00)
            s := mload(0x20)
        }
    }
    function overlapped(uint256 a, uint256 b) external pure returns (uint256 r) {
        assembly {
            mstore(0x00, a)
            mstore(0x10, b)
            r := mload(0x00)
        }
    }
    function afterCopy(uint256 a, bytes calldata d) external pure returns (uint256 r) {
        assembly {
            mstore(0x00, a)
            calldatacopy(0x00, d.offset, 32)
            r := mload(0x00)
        }
    }
    function branched(uint256 a, uint256 b, bool c) external pure returns (uint256 r) {
        assembly {
            mstore(0x80, a)
            if c { mstore(0x80, b) }
            r := mload(0x80)
        }
    }
    function run(uint256 a, uint256 b, uint256 c) external pure returns (bytes32 h, uint256 x) {
        assembly {
            mstore(0x00, a)
            mstore(0x20, b)
            mstore(0x40, c)
            h := keccak256(0x00, 0x60)
            x := mload(0x20)
        }
    }
    function runReading(uint256 a) external pure returns (uint256 x, uint256 y) {
        assembly {
            mstore(0x00, a)
            mstore(0x20, keccak256(0x00, 0x20))
            mstore(0x40, mload(0x00))
            x := mload(0x20)
            y := mload(0x40)
        }
    }
}
