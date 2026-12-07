// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

// EVM-profile dispatch with value-accepting and non-payable routes in one contract: the payable function
// dispatches ahead of the shared non-payable guard, the non-payable ones and a non-payable fallback behind it;
// a payable fallback keeps the per-route guards.
contract PayableRouteSplit {
    uint256 public last;
    function a() external returns (uint256) { return 1; }
    function b() external returns (uint256) { return 2; }
    function c() external returns (uint256) { return 3; }
    function pay() external payable returns (uint256) { last = msg.value; return msg.value; }
    fallback() external { last = 7; }
}

contract PayableRouteSplitPayableFallback {
    uint256 public last;
    function a() external returns (uint256) { return 1; }
    function b() external returns (uint256) { return 2; }
    function c() external returns (uint256) { return 3; }
    function pay() external payable returns (uint256) { last = msg.value; return msg.value; }
    fallback() external payable { last = msg.value + 1; }
}

contract PayableRouteSplitReceive {
    uint256 public last;
    function a() external returns (uint256) { return 1; }
    function b() external returns (uint256) { return 2; }
    function c() external returns (uint256) { return 3; }
    function pay() external payable returns (uint256) { last = msg.value; return msg.value; }
    receive() external payable { last = 11; }
    fallback() external { last = 13; }
}
