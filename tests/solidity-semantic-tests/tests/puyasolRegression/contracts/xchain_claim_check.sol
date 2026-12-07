// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// The owner claim in the note is checked before anything runs: on the create call, in the constructor that follows
// (here an initializer that reads msg.sender), and on a call without arguments, even one whose receive() never reads
// msg.sender.
contract XchainDeployer {
    address public immutable deployer = msg.sender;
}

contract XchainBareCall {
    uint256 public calls;

    receive() external payable { calls += 1; }
}
