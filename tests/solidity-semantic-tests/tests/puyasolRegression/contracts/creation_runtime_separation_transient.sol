// SPDX-License-Identifier: MIT
pragma solidity ^0.8.28;

// A contract with a deferred constructor and transient state: what a call leaves in transient storage is gone in
// the next transaction, as on EVM, also when the application runs its runtime program.
contract TransientLedger {
    uint256 public total;
    uint128 public transient pending;
    bool transient entered;

    constructor(uint256 start) {
        total = start;
    }

    function add(uint128 amount) external returns (uint128, bool, uint256) {
        require(!entered, "entered");
        entered = true;
        pending += amount;
        total += pending;
        return (pending, entered, total);
    }
}
