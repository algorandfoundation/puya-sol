// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

// puyasolRegression — NOT an o.g. semantic test.
// Yul that reaches an unnamed bytes/string through free-memory-pointer
// arithmetic must see the object (reads and writes), while Yul confined to
// the scratch words below 0x40 leaves the frame's values alone.
contract MemoryYulUnnamedBytes {
    function walkToBytes(uint256 x) external pure returns (uint256 len, uint256 first) {
        bytes memory b = abi.encodePacked(x, x);
        assembly {
            let start := sub(mload(0x40), 96)
            len := mload(start)
            first := mload(add(start, 32))
        }
    }

    function walkToString() external pure returns (uint256 len, bytes32 head) {
        string memory s = "hello";
        assembly {
            let start := sub(mload(0x40), 64)
            len := mload(start)
            head := mload(add(start, 32))
        }
    }

    function writeThroughWalk() external pure returns (uint8) {
        bytes memory b = new bytes(32);
        assembly {
            let start := sub(mload(0x40), 64)
            mstore(add(start, 32), 0x2a)
        }
        return uint8(b[31]);
    }

    function scratchOnly(uint256 x) external pure returns (uint256, bytes32) {
        uint256[] memory a = new uint256[](2);
        a[0] = x;
        bytes memory b = abi.encodePacked(x);
        bytes32 h;
        assembly {
            mstore(0, x)
            mstore(0x20, 7)
            h := keccak256(0, 0x40)
        }
        return (a[0] + b.length, h);
    }
}
