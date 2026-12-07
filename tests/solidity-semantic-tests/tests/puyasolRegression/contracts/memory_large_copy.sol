// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

contract MemoryLargeCopy {
    function overlap(uint dst, uint src, uint count) external pure returns (bytes memory result) {
        bytes memory a = new bytes(6000);
        assembly {
            let data := add(a, 32)
            for { let i := 0 } lt(i, 188) { i := add(i, 1) } {
                mstore(add(data, mul(i, 32)), and(i, 255))
            }
            mcopy(add(data, dst), add(data, src), count)
        }
        uint[8] memory samples = [uint(0), 31, 32, 4064, 4095, 4096, 4991, 5000];
        result = new bytes(8);
        for (uint i; i < 8; ++i) result[i] = a[dst + samples[i]];
    }

    function empty() external pure returns (uint) {
        assembly { mcopy(not(0), not(0), 0) }
        return 42;
    }

    function outOfBounds(uint dst, uint src, uint count) external pure returns (uint) {
        assembly { mcopy(dst, src, count) }
        return 42;
    }
}
