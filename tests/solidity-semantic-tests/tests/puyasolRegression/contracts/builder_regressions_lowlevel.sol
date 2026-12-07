// SPDX-License-Identifier: MIT
pragma solidity ^0.8.24;
// A failing delegatecall returns false on EVM.
contract Failing {
    uint256 public x;
    function boom() external { x = 1; revert("no"); }
}
contract Delegator {
    uint256 public x;
    function viaFail(address target) external returns (bool ok) {
        x = 2;
        (ok,) = target.delegatecall(abi.encodeWithSignature("boom()"));
    }
}
