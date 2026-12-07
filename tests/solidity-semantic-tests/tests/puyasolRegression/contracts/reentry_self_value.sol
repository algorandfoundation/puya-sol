// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

/// Low-level self-calls without data under --reentrant-calls: each runs receive() in a frame.
contract SelfPay {
    uint256 public hits;
    receive() external payable { hits += 1; }
    function viaCall() external returns (bool ok) { (ok, ) = address(this).call{value: 1000}(""); }
    function viaEmpty() external returns (bool ok) { (ok, ) = address(this).call(""); }
    function viaTransfer() external { payable(address(this)).transfer(1000); }
    function viaSend() external returns (bool) { return payable(address(this)).send(1000); }
}
