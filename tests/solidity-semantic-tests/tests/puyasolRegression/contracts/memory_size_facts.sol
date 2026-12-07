// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

contract MemorySizeFacts {
    uint constant SMALL = 1 + 2;
    uint constant LARGE = 200 * 25;
    struct A { uint32 x; bytes4 y; }
    struct B { uint32 first; bytes4 second; }
    function touchA(A memory a) internal pure { a.x += 1; }
    function touchB(B memory b) internal pure { b.first += 2; }
    function nominal(A memory a, B memory b) external pure returns (A memory, B memory) {
        touchA(a); touchB(b); return (a, b);
    }
    function constantSmall() external pure returns (uint16[] memory) {
        uint16[] memory a = new uint16[](SMALL); a[2] = 7; return a;
    }
    function constantLarge() external pure returns (uint) {
        bytes memory a = new bytes(LARGE); a[LARGE - 1] = 0x2a; return uint8(a[LARGE - 1]);
    }
    function literalLarge() external pure returns (uint) {
        bytes memory a = new bytes(5000); return a.length;
    }
    function packedBoolCapacity() external pure returns (uint) {
        bool[] memory a = new bool[](32752); return a.length;
    }
}
