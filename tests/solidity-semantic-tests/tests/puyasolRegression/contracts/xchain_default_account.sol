// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

import "libs/AVM.sol";

// Under --contract-abi evm a caller's address is its exact 160-bit identity: an Ethereum key's E, through the
// default xchain account template, or an application's address. An Algorand account has none, and reading
// msg.sender for it reverts. Payments to E reach A(E), the LogicSig account E's key controls.
contract XchainDefault {
    mapping(address => uint256) public credits;

    // A bare call (no arguments) from A(E) names E too: the claim is in the note.
    receive() external payable { credits[msg.sender] += msg.value; }

    function whoami() external view returns (address) { return msg.sender; }

    function avmSender() external view returns (address) { return Txn.sender(); }

    function credit(uint256 amount) external { credits[msg.sender] += amount; }

    function withdraw(uint256 amount) external {
        credits[msg.sender] -= amount;
        payable(msg.sender).transfer(amount);
    }
}
