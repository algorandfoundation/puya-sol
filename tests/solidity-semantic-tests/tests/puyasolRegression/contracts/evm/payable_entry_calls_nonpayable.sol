// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// A payable function that calls a non-payable public function directly, through a local function pointer and through a
// stored one, with a payment attached.
contract PayableEntryCallsNonpayable {
    uint256 public count;
    function() internal stored;
    function record() public { count++; }
    function record2(uint256 by) public returns (uint256) { count += by; return count; }
    function payDirect() public payable returns (uint256) { record(); return count; }
    function payVia() public payable returns (uint256) { function() internal fp = record; fp(); return count; }
    function payVia2() public payable returns (uint256) { function(uint256) internal returns (uint256) fp = record2; return fp(5); }
    function setStored() public { stored = record; }
    function payStored() public payable returns (uint256) { stored(); return count; }
    receive() external payable { record(); }
}
