// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// Yul conditions and byte() over values carried as address/contract or bool.
contract YulScalarCarriers {
    function ifAddress(address a) external pure returns (uint256 r) {
        assembly {
            if a { r := 1 }
        }
    }

    function ifContract() external view returns (uint256 r) {
        YulScalarCarriers self = this;
        assembly {
            if self { r := 2 }
        }
    }

    function loopWhileAddress(address a) external pure returns (uint256 n) {
        assembly {
            for {} a {} {
                n := add(n, 1)
                a := 0
            }
        }
    }

    function byteOfComparison(uint256 a, uint256 b) external pure returns (uint256 hi, uint256 lo) {
        assembly {
            hi := byte(0, lt(a, b))
            lo := byte(31, lt(a, b))
        }
    }
}
