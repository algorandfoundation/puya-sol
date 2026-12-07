// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

/// A delegatecall target, built with --delegatable alone: it makes no delegatecall.
contract SplitTarget {
    uint256 public count;

    function bump(uint256 by) external returns (uint256) {
        count += by;
        return count;
    }
}
