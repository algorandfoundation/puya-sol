// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

contract MemoryConcatArguments {
    function direct() external pure returns (bytes memory) {
        bytes memory a = hex"6162";
        return bytes.concat(a, a[0] = 0x71);
    }

    function selected(bool pick) external pure returns (bytes memory) {
        bytes memory a = hex"6162";
        bytes memory b = hex"6364";
        return bytes.concat(pick ? a : b, a[0] = 0x71);
    }
}
