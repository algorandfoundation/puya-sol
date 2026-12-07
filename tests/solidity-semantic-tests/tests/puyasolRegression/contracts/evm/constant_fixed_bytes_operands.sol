// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// Bitwise operations, shifts and conversions whose operands are all constants of a fixed-bytes or integer type.
contract ConstantFixedBytesOperands {
    // constant fixed-bytes operands: the backend may fold these; the frontend's width facts assume N bytes
    function k1() external pure returns (bytes2, bytes2, bytes2, bytes2) {
        return (bytes2(0x00ff) & bytes2(0x0ff0), bytes2(0x00f0) | bytes2(0x000f), bytes2(0x00ff) ^ bytes2(0x00f0), ~bytes2(0xffff));
    }
    function k2() external pure returns (bytes4, bytes4, bytes32, bytes32) {
        return (bytes4(0x00000001) << 8, bytes4(0x01000000) >> 28, bytes32(uint256(0)) | bytes32(uint256(1)), ~bytes32(type(uint256).max));
    }
    function k3() external pure returns (uint256, uint256, uint128, bytes32) {
        uint256 z = uint256(bytes32(0)) & uint256(3);
        return (uint256(5) & uint256(3), z | 0, uint128(1) ^ uint128(1), bytes32(uint256(5) & uint256(2)));
    }
    function k4() external pure returns (uint32, uint64, bytes4, bytes8) {
        return (uint32(bytes4(0x00000000)), uint64(bytes8(0)), bytes4(uint32(0)), bytes8(uint64(1) >> 1));
    }
    function k5() external pure returns (bool, bool, bool, bytes1) {
        return (bytes2(0x0001) < bytes2(0x0100), (bytes2(0x00ff) & bytes2(0xff00)) == bytes2(0), bytes4(0) == bytes4(uint32(0)), bytes1(0x00) | bytes1(0x00));
    }
    function k6(bytes2 b) external pure returns (bytes2, bytes2, uint16, bytes32) {
        bytes2 m = bytes2(0x00ff) & bytes2(0x0ff0);
        return (b & m, b | (bytes2(0x000f) ^ bytes2(0x000f)), uint16(m), bytes32(m));
    }
    function k7() external pure returns (int8, int16, int256, uint8) {
        return (int8(-1) & int8(1), int16(int8(-128)) ^ int16(0), int256(int8(-1)) | int256(0), uint8(0) | uint8(0));
    }
}
