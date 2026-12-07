// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

contract MsgValueReceiver {
    uint256 public credited;
    uint256 public pings;

    function deposit() external payable {
        credited += msg.value;
    }

    function depositAssembly() external payable {
        uint256 value;
        assembly { value := callvalue() }
        credited += value;
    }

    function ping() external {
        pings += 1;
    }
}
