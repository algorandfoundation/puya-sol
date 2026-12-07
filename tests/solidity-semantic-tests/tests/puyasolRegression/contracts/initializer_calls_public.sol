// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

/// A state-variable initializer that calls a public function: the function is called inside the contract.
contract InitializerCallsPublic {
    uint256 public x = seed();
    uint256 public y = twice(x);

    function seed() public pure returns (uint256) {
        return 42;
    }

    function twice(uint256 value) public pure returns (uint256) {
        return 2 * value;
    }
}
