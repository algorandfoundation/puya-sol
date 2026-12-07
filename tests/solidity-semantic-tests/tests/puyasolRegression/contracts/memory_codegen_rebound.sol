// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

contract MemoryCodegenRebound {
    function rebound() external pure returns (uint) {
        uint[1] memory p;
        // No Yul memory opcode: the later typed write dirties future memory.
        assembly { p := 0x120 }
        p[0] = 99;
        new uint[](2);
        uint[] memory a = new uint[](1);
        return a[0];
    }
}
