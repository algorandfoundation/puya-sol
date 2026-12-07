// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

contract SharedGuardArguments {
    uint256 public counter;

    modifier ordered(uint256 first, uint256 second, uint256 third) {
        require(second == first + 1 && third == second + 1, "argument order");
        _;
    }

    function prefix(uint256 x) external ordered(x, ++x, ++x) returns (uint256) { return x; }
    function postfix(uint256 x) external ordered(x++, x++, x++) returns (uint256) { return x; }
    function narrow(uint8 x) external ordered(x, ++x, ++x) returns (uint256) { return x; }
    function state() external ordered(counter, ++counter, ++counter) returns (uint256) { return counter; }
}
