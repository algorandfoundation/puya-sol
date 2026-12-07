// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

contract MemoryAbiWordArrays {
    function words(uint n, uint kind) external pure returns (uint, bytes1, bytes1, bytes1, uint) {
        uint[] memory a = new uint[](n);
        if (n != 0) { a[0] = 0x12; a[n - 1] = 0x34; }
        if (n > 2) a[n / 2] = 0x56;
        bytes memory b = kind == 0 ? abi.encode(a) : kind == 1
            ? abi.encodePacked(bytes1(0xab), a) : abi.encodeWithSelector(bytes4(0x12345678), a);
        uint start = kind == 0 ? 64 : kind == 1 ? 1 : 68;
        if (n == 0) return (b.length, 0, 0, 0, 0);
        return (b.length, b[start + 31], b[start + (n / 2) * 32 + 31], b[start + n * 32 - 1], a[0]);
    }
    function native(uint[] calldata a, bool packed) external pure returns (bytes memory) {
        return packed ? abi.encodePacked(bytes1(0xab), a) : abi.encode(a);
    }
    function signed(int[] calldata a) external pure returns (bytes memory) { return abi.encode(a); }
    function fixedBytes(bytes32[] calldata a) external pure returns (bytes memory) { return abi.encode(a); }
    function fixedArray(uint[3] memory a) external pure returns (bytes memory b, uint end) {
        b = abi.encode(a);
        assembly { end := mload(0x40) }
    }
}
