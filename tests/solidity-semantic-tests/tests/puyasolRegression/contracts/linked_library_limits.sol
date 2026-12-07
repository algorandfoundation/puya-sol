// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// A linked library call is an application call: its result comes back in the callee's log, which holds at most
// 1,024 bytes.
library LinkedLimitsLib {
    function make(uint256 n) public pure returns (bytes memory r) { r = new bytes(n); }
}

contract LinkedLimits {
    uint256 public last;

    function result(uint256 n) external returns (uint256) {
        last = LinkedLimitsLib.make(n).length;
        return last;
    }
}
