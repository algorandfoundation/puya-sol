// SPDX-License-Identifier: MIT
pragma solidity ^0.8.26;

// --revert-strings strip, as solc: string reasons revert with no data; custom
// errors keep their payloads.
contract Strip {
    error E(uint256 v);
    uint256 public n;
    function bump() internal returns (uint256) { return ++n; }
    function req(bool c) external pure { require(c, "nope"); }
    function rev() external pure { revert("nope"); }
    function reqErr(bool c) external { require(c, E(bump())); }
    function revErr() external pure { revert E(7); }
    function asrt(bool c) external pure { assert(c); }
}
