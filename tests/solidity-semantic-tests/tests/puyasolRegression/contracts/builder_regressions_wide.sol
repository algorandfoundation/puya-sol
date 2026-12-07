// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

/// Typed calls with 15, 16 and 20 parameters (above 15 parameters, ARC-4 packs the 15th and later into one tuple).
contract Wide {
    function w15(uint64 a1, uint64 a2, uint64 a3, uint64 a4, uint64 a5, uint64 a6, uint64 a7, uint64 a8,
        uint64 a9, uint64 a10, uint64 a11, uint64 a12, uint64 a13, uint64 a14, uint64 a15)
        external pure returns (uint64)
    {
        return a1 + a2 * 2 + a3 * 3 + a4 * 4 + a5 * 5 + a6 * 6 + a7 * 7 + a8 * 8 + a9 * 9 + a10 * 10
            + a11 * 11 + a12 * 12 + a13 * 13 + a14 * 14 + a15 * 15;
    }

    function w16(uint64 a1, uint64 a2, uint64 a3, uint64 a4, uint64 a5, uint64 a6, uint64 a7, uint64 a8,
        uint64 a9, uint64 a10, uint64 a11, uint64 a12, uint64 a13, uint64 a14, string calldata s, uint64 a16)
        external pure returns (uint64)
    {
        return a1 + a2 * 2 + a3 * 3 + a4 * 4 + a5 * 5 + a6 * 6 + a7 * 7 + a8 * 8 + a9 * 9 + a10 * 10
            + a11 * 11 + a12 * 12 + a13 * 13 + a14 * 14 + uint64(bytes(s).length) * 100 + a16 * 1000;
    }

    function w20(uint256 a, bool b1, string memory s, address x, uint8 c, int32 d, uint256[] memory arr,
        uint64[2] memory fx, bool b2, bytes memory by, uint16 e, uint64 f, uint64 g, uint64 h,
        bool b3, bool b4, string memory s2, int128 i, uint32[] memory arr2, uint64 j)
        public pure returns (uint256 r)
    {
        r = a + (b1 ? 2 : 0) + bytes(s).length * 3 + (uint256(bytes32(abi.encode(x))) % 1000) * 5 + uint256(c) * 7;
        r += uint256(int256(d) + 1000) * 11 + arr.length * 13 + (arr.length > 0 ? arr[0] : 0) * 17;
        r += uint256(fx[0]) * 19 + uint256(fx[1]) * 23 + (b2 ? 29 : 0) + by.length * 31 + uint256(e) * 37;
        r += uint256(f) * 41 + uint256(g) * 43 + uint256(h) * 47 + (b3 ? 53 : 0) + (b4 ? 59 : 0);
        r += bytes(s2).length * 61 + uint256(int256(i) + 1000000) * 67 + arr2.length * 71;
        r += (arr2.length > 1 ? uint256(arr2[1]) : 0) * 73 + uint256(j) * 79;
    }

    function selfGo() external returns (uint256) {
        uint256[] memory arr = new uint256[](2);
        arr[0] = 9;
        uint32[] memory arr2 = new uint32[](3);
        arr2[1] = 77;
        return this.w20(1000, true, "abc", address(0x1234), 200, -7, arr, [uint64(3), 4], false, hex"0102",
            65000, 11, 12, 13, true, false, "hello", -12345, arr2, 99);
    }
}

contract WideCaller {
    function go15(Wide t) external view returns (uint64) {
        return t.w15(1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15);
    }

    function go16(Wide t) external view returns (uint64) {
        return t.w16(1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, "xyz", 16);
    }

    function go20(Wide t) external view returns (uint256) {
        uint256[] memory arr = new uint256[](2);
        arr[0] = 9;
        uint32[] memory arr2 = new uint32[](3);
        arr2[1] = 77;
        return t.w20(1000, true, "abc", address(0x1234), 200, -7, arr, [uint64(3), 4], false, hex"0102",
            65000, 11, 12, 13, true, false, "hello", -12345, arr2, 99);
    }

    function viaPointer(Wide t) external view returns (uint64) {
        function(uint64, uint64, uint64, uint64, uint64, uint64, uint64, uint64, uint64, uint64, uint64, uint64,
            uint64, uint64, string memory, uint64) external view returns (uint64) f = t.w16;
        return f(1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, "xyz", 16);
    }
}
