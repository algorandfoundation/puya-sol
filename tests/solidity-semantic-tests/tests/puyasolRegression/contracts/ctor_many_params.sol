// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

/// Constructors with 16 and 20 parameters (static and dynamic): the ARC-4
/// router reads parameters 15 and on as one tuple in the last argument.
contract Wide16 {
    bytes32 public h;

    constructor(uint256 a0, uint8 a1, bool a2, bytes memory a3, uint64 a4, string memory a5, uint256 a6,
        uint16 a7, bytes32 a8, uint256 a9, bool a10, uint256 a11, bytes memory a12, uint32 a13, bool a14,
        uint256 a15) {
        h = keccak256(abi.encode(a0, a1, a2, a3, a4, a5, a6, a7, a8, a9, a10, a11, a12, a13, a14, a15));
    }
}

contract Wide20 {
    bytes32 public h;

    constructor(uint256 a0, uint8 a1, bool a2, bytes memory a3, uint64 a4, string memory a5, uint256 a6,
        uint16 a7, bytes32 a8, uint256 a9, bool a10, uint256 a11, bytes memory a12, uint32 a13, bool a14,
        uint256 a15, string memory a16, bool a17, uint128 a18, bytes memory a19) {
        h = keccak256(abi.encode(a0, a1, a2, a3, a4, a5, a6, a7, a8, a9, a10, a11, a12, a13, a14,
            a15, a16, a17, a18, a19));
    }
}

contract WideMaker {
    function make16() external returns (bytes32) {
        Wide16 c = new Wide16(1, 2, true, hex"0a0b", 4, "five", 6, 7, bytes32(uint256(8)), 9, false, 11,
            hex"0c0d0e", 13, true, 15);
        return c.h();
    }

    function make20() external returns (bytes32) {
        Wide20 c = new Wide20(1, 2, true, hex"0a0b", 4, "five", 6, 7, bytes32(uint256(8)), 9, false, 11,
            hex"0c0d0e", 13, true, 15, "sixteen", true, 18, hex"13");
        return c.h();
    }
}
