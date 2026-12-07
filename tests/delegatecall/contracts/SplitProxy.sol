// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

/// A delegatecall caller, built with --delegate-calls alone: nobody delegatecalls it.
contract SplitProxy {
    uint256 public count;

    function run(address target, bytes calldata data) external returns (bytes memory) {
        (bool ok, bytes memory ret) = target.delegatecall(data);
        require(ok);
        return ret;
    }
}
