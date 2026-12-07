// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;
import {Scratch} from "libs/AVM.sol";

contract MemoryCodegenNative {
    function dirty() external returns (uint) {
        bytes memory page = new bytes(4096);
        page[95] = 0x80;
        page[191] = 0x63;
        Scratch.storeBytes(251, page); // memory page 0 (the top five slots by default)
        uint[] memory a = new uint[](1);
        return a[0];
    }
    function unaligned() external returns (bytes memory) {
        bytes memory page = new bytes(4096);
        page[94] = 0x0f;
        page[95] = 0xff;
        Scratch.storeBytes(251, page); // memory page 0 (the top five slots by default)
        return hex"010203";
    }
    function wide() external returns (bytes memory) {
        bytes memory page = new bytes(4096);
        page[80] = 0x01;
        page[95] = 0x80;
        Scratch.storeBytes(251, page); // memory page 0 (the top five slots by default)
        return hex"010203";
    }
}
