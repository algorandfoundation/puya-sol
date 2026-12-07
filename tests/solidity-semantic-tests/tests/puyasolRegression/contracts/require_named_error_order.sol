// SPDX-License-Identifier: MIT
pragma solidity ^0.8.27;

error E(uint256 a, uint256 b);

/// A custom error with named arguments given out of order: the payload is in declaration order
/// (solc 0.8.37 fixed via-IR `require`, which used call-site order).
contract RequireNamedErrorOrder {
    function named(bool ok) external pure { require(ok, E({b: 2, a: 1})); }
    function positional(bool ok) external pure { require(ok, E(1, 2)); }
    function reverted() external pure { revert E({b: 2, a: 1}); }
}
