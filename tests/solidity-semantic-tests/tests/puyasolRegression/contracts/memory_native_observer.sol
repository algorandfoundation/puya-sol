// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;
import {Scratch} from "libs/AVM.sol";

contract MemoryNativeObserver {
    function observe(uint index) external view returns (bytes1) {
        uint16[1] memory a;
        a[0] = 0x1234;
        // A native scratch read observes the arena without a Yul mload.
        return Scratch.loadBytesSelf(251)[index];
    }
}
