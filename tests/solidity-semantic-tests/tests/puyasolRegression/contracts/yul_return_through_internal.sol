// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

/// A Yul `return` reached through an internal function ends the whole call with the region as its return data,
/// also in a function that declares no result.
contract YulReturnThroughInternal {
    uint256 public counter;

    function stop(uint256 x) internal pure {
        assembly {
            mstore(0, x)
            return(0, 32)
        }
    }

    function viaFunction(uint256 x) external {
        counter = x;
        stop(x);
        counter = 1;
    }

    function viaYulFunction(uint256 x) public {
        counter = x;
        assembly {
            function halt(v) {
                mstore(0, v)
                return(0, 32)
            }
            halt(x)
        }
        counter = 2;
    }

    function withResult(uint256 x) external returns (uint256) {
        counter = x;
        stop(x);
        return 3;
    }
}
