// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// A fallback that re-points its calldata parameter under a modifier that runs the body more than once. Under
// legacy every run starts where the last one left `data`; under IR every run starts from the whole calldata.

contract RepointedTwice {
    uint256 public total;

    modifier twice() { _; _; }

    fallback(bytes calldata data) external twice returns (bytes memory) {
        uint256 word;
        assembly { word := calldataload(data.offset) }
        total += word >> 248;
        data = data[1:];
        return data;
    }
}

contract RepointedFourTimes {
    uint256 public total;

    modifier twice() { _; _; }

    fallback(bytes calldata data) external twice twice returns (bytes memory) {
        uint256 word;
        assembly { word := calldataload(data.offset) }
        total += word >> 248;
        data = data[1:];
        return data;
    }
}
