// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

contract MemoryReturnSharing {
    function pair() internal pure returns (uint[] memory, uint[] memory) {
        uint[] memory a = new uint[](1);
        return (a, a);
    }
    function named() internal pure returns (uint[] memory a, uint[] memory b) {
        a = new uint[](1); b = a;
    }
    function forward() internal pure returns (uint[] memory, uint[] memory) { return pair(); }
    function mixed() internal pure returns (uint, uint[] memory, uint[] memory) {
        uint[] memory a = new uint[](1); return (3, a, a);
    }
    function explicitAlias() external pure returns (uint) {
        (uint[] memory a, uint[] memory b) = pair(); a[0] = 9; return b[0];
    }
    function namedAlias() external pure returns (uint) {
        (uint[] memory a, uint[] memory b) = named(); b[0] = 9; return a[0];
    }
    function forwardedAlias() external pure returns (uint) {
        (uint[] memory a, uint[] memory b) = forward(); a[0] = 9; return b[0];
    }
    function mixedAlias() external pure returns (uint) {
        (uint x, uint[] memory a, uint[] memory b) = mixed(); a[0] = 6; return b[0] + x;
    }
    function discardedAlias() external pure returns (uint) {
        (, uint[] memory b) = pair(); b[0] = 9; return b[0];
    }
}
