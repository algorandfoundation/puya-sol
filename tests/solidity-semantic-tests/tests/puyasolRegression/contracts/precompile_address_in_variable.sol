// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

/// solc: a call to address 2 runs SHA-256 and a call to address 4 returns its input, whether the address is a
/// literal or comes from a variable.
contract PrecompileAddressInVariable {
    function literal(bytes calldata data) external view returns (bool ok, bytes memory out) {
        (ok, out) = address(2).staticcall(data);
    }
    function staticVariable(address target, bytes calldata data) external view returns (bool ok, bytes memory out) {
        (ok, out) = target.staticcall(data);
    }
    function callVariable(address target, bytes calldata data) external returns (bool ok, bytes memory out) {
        (ok, out) = target.call(data);
    }
    function balanceVariable(address target) external view returns (uint256) {
        return target.balance;
    }
}
