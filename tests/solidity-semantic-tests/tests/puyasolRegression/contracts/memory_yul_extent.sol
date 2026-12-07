// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

// puyasolRegression — NOT an o.g. semantic test.
// Yul offsets derived from a named memory object: inside the object's
// allocation they see the object (padding reads zero), a static walk into
// the next object sees that object, and a read past the last allocation
// sees fresh memory, zero.
contract MemoryYulExtent {
    struct S { uint256 a; uint256 b; }

    function wrappedDisplacement() external pure returns (uint256 w) {
        uint256[1] memory previous;
        previous[0] = 7;
        S memory s = S(1, 2);
        assembly {
            w := mload(add(s, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffe0))
        }
    }

    function structNeighbour() external pure returns (uint256 w) {
        S memory s = S(1, 2);
        uint256[] memory arr = new uint256[](1);
        arr[0] = 7;
        assembly { w := mload(add(s, 0x40)) }
    }

    function paddingRead() external pure returns (bytes32 w) {
        bytes memory b = new bytes(33);
        b[32] = 0xAA;
        assembly { w := mload(add(b, 0x40)) }
    }

    function pastAllocation() external pure returns (bytes32 w) {
        bytes memory b = new bytes(1);
        assembly { w := mload(add(b, 0x40)) }
    }

    function ecdsaShape(bytes memory sig) external pure returns (bytes32 r, bytes32 s, uint8 v) {
        assembly {
            r := mload(add(sig, 0x20))
            s := mload(add(sig, 0x40))
            v := byte(0, mload(add(sig, 0x60)))
        }
    }

    function arenaBytes(uint256 n) external pure returns (bytes32 w) {
        bytes memory b = new bytes(n);
        b[n - 1] = 0xAA;
        assembly { w := mload(add(b, 0x40)) }
    }

    function arenaArray(uint256 n) external pure returns (uint256 w) {
        uint256[] memory a = new uint256[](n);
        if (n > 0) a[0] = 5;
        assembly { w := mload(add(a, 0x20)) }
    }

    function paddingWriteZero() external pure returns (uint8) {
        bytes memory b = new bytes(20);
        assembly { mstore(add(b, 0x20), shl(96, 0x1122334455667788990011223344556677889900)) }
        return uint8(b[0]);
    }

    function paddingWriteNonzero() external pure returns (uint8) {
        bytes memory b = new bytes(20);
        assembly { mstore(add(b, 0x20), not(0)) }
        return uint8(b[0]);
    }
}
