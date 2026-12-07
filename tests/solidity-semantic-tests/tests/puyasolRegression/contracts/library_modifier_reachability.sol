// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

function nonZero(uint256 x) pure returns (bool) {
    return x != 0;
}

/// A public or external library function's modifier, and what the modifier calls: the program's reachable set took
/// only library and free *functions* past solc's call graph (which does not enter public library calls), so the
/// modifier's callees were called but never emitted (puya-sol: "unresolved root subroutine id '__solfn_N'"; the
/// full-compilation bench's CapToken, VaultLogic's `whenNotPaused($, asset)` calling the private `_whenNotPaused`).
library Vault {
    struct S {
        bool paused;
        uint256 total;
    }

    modifier whenNotPaused(S storage $) {
        _whenNotPaused($);
        _;
    }

    modifier positive(uint256 x) {
        require(nonZero(x), "zero");
        _;
    }

    modifier bounded(uint256 x) {
        require(_cap(x) == x, "cap");
        _;
    }

    function _whenNotPaused(S storage $) private view {
        _requireNot($.paused);
    }

    function _requireNot(bool flag) private pure {
        require(!flag, "paused");
    }

    function _cap(uint256 x) internal pure returns (uint256) {
        return x > 1000 ? 1000 : x;
    }

    function deposit(S storage $, uint256 x) public whenNotPaused($) positive(x) returns (uint256) {
        $.total += x;
        return $.total;
    }

    function bump(uint256 x) external bounded(x) returns (uint256) {
        return x + 1;
    }

    function withdraw(S storage $, uint256 x) internal whenNotPaused($) returns (uint256) {
        $.total -= x;
        return $.total;
    }
}

contract LibraryModifierReachability {
    Vault.S internal vault;

    function setPaused(bool paused) external {
        vault.paused = paused;
    }

    function deposit(uint256 x) external returns (uint256) {
        return Vault.deposit(vault, x);
    }

    function bump(uint256 x) external returns (uint256) {
        return Vault.bump(x);
    }

    function withdraw(uint256 x) external returns (uint256) {
        return Vault.withdraw(vault, x);
    }
}
