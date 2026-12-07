// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

interface Callee {
    function poke(uint256 value) external;
}

contract ReentryCallOut {
    uint256 public total;

    function run(Callee callee, uint256 value) external {
        callee.poke(value);
        total += value;
    }
}
