// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// Reads and writes of one storage word through two pointers that may be equal, through an alias between two writes,
// across a call, inside a conditional, and through equal run-time indices of dynamic, packed and fixed arrays.
contract StorageWordsThroughAliases {
    struct P { uint64 x; uint64 y; uint128 z; uint256 w; }
    mapping(uint256 => P) m;
    uint256[] arr;
    uint128[] parr;
    uint256[8] fixedArr;
    P direct;
    // aliasing pointers into one packed word
    function t1(uint256 k1, uint256 k2) external returns (uint256, uint256, uint256) {
        P storage p = m[k1]; P storage q = m[k2];
        p.x = 1; q.y = 2; p.z = 3;
        return (p.x, p.y, q.z);
    }
    // dead-write candidate with an aliasing read between
    function t3(uint256 k1, uint256 k2) external returns (uint256, uint256) {
        P storage p = m[k1]; P storage q = m[k2];
        p.w = 1; uint256 x = q.w; p.w = 2;
        return (x, q.w);
    }
    function g(uint256 k) internal returns (uint256) { m[k].w = 77; return 1; }
    function t5(uint256 k) external returns (uint256, uint256) {
        m[k].w = 5;
        uint256 x = g(k) + m[k].w;
        return (x, m[k].w);
    }
    function t8(uint256 k, bool c) external returns (uint256, uint256) {
        P storage p = m[k];
        p.w = 9; p.z = 4;
        uint256 x = c ? p.w : p.z;
        p.w = x + 1;
        return (c ? p.w : 0, p.z);
    }
    // array elements with possibly equal runtime indices
    function t9(uint256 i, uint256 j) external returns (uint256, uint256) {
        while (arr.length < 4) arr.push(0);
        arr[i] = 10; arr[j] = 20; arr[0] = arr[0] + 1;
        return (arr[i], arr[0]);
    }
    function t10(uint256 i, uint256 j) external returns (uint256, uint256, uint256) {
        while (parr.length < 6) parr.push(0);
        parr[i] = 10; parr[j] = 20; uint256 a = parr[i]; parr[i] = uint128(a + 1);
        return (parr[i], parr[j], parr[i ^ 1]);
    }
    function t11(uint256 i) external returns (uint256, uint256) {
        fixedArr[0] = 1; fixedArr[i] = 2; uint256 a = fixedArr[0]; fixedArr[0] = a + 5; fixedArr[i] += 1;
        return (fixedArr[0], fixedArr[i]);
    }
    // declared packed struct: read, write neighbour word, write
    function t12() external returns (uint256, uint256, uint256, uint256) {
        uint256 a = direct.w; direct.x = 3; direct.w = a + 1; direct.z = uint128(direct.w) + direct.x;
        return (direct.x, direct.y, direct.z, direct.w);
    }
    function get(uint256 k) external view returns (uint256, uint256, uint256, uint256) { P storage p = m[k]; return (p.x, p.y, p.z, p.w); }
}
