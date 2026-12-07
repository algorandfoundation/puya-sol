// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

library Shapes {
    struct Point {
        uint256 x;
        uint256 y;
    }

    enum Kind {
        Small,
        Large
    }

    type Width is uint256;

    function area(uint256 a, uint256 b) internal pure returns (uint256) {
        return a * b;
    }
}
