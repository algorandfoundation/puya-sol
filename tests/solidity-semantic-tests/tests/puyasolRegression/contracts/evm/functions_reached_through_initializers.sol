// SPDX-License-Identifier: MIT
pragma solidity ^0.8.21;

// Internal functions referenced only by a state variable's initializer, by the constructor and by a pushed pointer
// array, called after deployment; modifiers on fallback and receive.
contract FunctionsReachedThroughInitializers {
    uint256 public t;
    function() internal returns (uint256) fp = hidden;
    function(uint256) internal returns (uint256) fp2;
    function() internal returns (uint256)[] list;
    constructor() { fp2 = hidden2; list.push(hidden3); }
    function hidden() internal returns (uint256) { t += 1; return 42; }
    function hidden2(uint256 x) internal returns (uint256) { t += 2; return x * 2; }
    function hidden3() internal returns (uint256) { t += 3; return 7; }
    function never() internal pure returns (uint256) { return 1; }
    function call1() public returns (uint256) { return fp(); }
    function call2(uint256 x) public returns (uint256) { return fp2(x); }
    function call3() public returns (uint256) { return list[0](); }
    modifier counted() { t += 100; _; t += 1000; }
    fallback() external counted { t += 10; }
    receive() external payable counted { t += 20; }
}
