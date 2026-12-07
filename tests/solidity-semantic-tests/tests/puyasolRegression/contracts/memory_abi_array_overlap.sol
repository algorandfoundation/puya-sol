// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

contract MemoryAbiArrayOverlap {
    function overlap() external pure returns (uint, uint, uint, uint) {
        uint[4] memory a = [uint(11), 22, 33, 44];
        assembly { mstore(0x40, a) }
        bytes memory b = abi.encode(a);
        uint x; uint y; uint z; uint w;
        assembly {
            x := mload(add(b, 32))
            y := mload(add(b, 64))
            z := mload(add(b, 96))
            w := mload(add(b, 128))
        }
        return (x, y, z, w);
    }
    function dirty(uint value) external pure returns (bytes memory) {
        uint8[] memory a = new uint8[](1);
        assembly { mstore(add(a, 32), value) }
        return abi.encode(a);
    }
}
