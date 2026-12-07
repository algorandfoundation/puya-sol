// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

/// Calls itself, so it is built with delegate copies (and publishes its
/// runtime program) without --delegatable. Slots mirror Caller's.
contract SelfCaller {
    uint256 public count;  // Caller.count
    uint256 public hits;   // Caller.lastSender
    function a() external returns (uint256) { return this.b(); }
    function b() external pure returns (uint256) { return 1; }
    function g(uint256 v) external { count = v; }
    fallback() external { hits += 1; }
}
