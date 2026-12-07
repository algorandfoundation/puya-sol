// SPDX-License-Identifier: MIT
pragma solidity >=0.8.28;
import {Txn} from "libs/AVM.sol";

contract MemoryScratchCapacity {
    address transient owner;
    uint transient marker;

    function check(uint offset) external returns (bool, uint, uint) {
        owner = Txn.sender();
        marker = 0x1234;
        uint value;
        assembly { mstore(offset, 0x5678) value := mload(offset) }
        return (owner == Txn.sender(), marker, value);
    }

    function overrun(uint offset) external pure returns (uint value) {
        assembly { mstore(offset, 0x99) value := mload(offset) }
    }
}
