// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// Tuple assignments: swaps of locals, state variables, array elements, struct members, mapping entries and memory
// references, rotations, nested tuples and gaps, right sides from abi.decode, function pointers and conditionals,
// index side effects, storage strings and dynamic arrays.
contract TupleAssignmentForms {
    uint256 a; uint256 b;
    uint256[2] arr;
    struct S { uint256 x; uint256 y; }
    S s;
    mapping(uint256 => uint256) m;
    string s1; string s2;
    uint256[] d1; uint256[] d2;

    function two() internal pure returns (uint256, uint256) { return (7, 9); }

    function condSwapLocal(bool c, uint256 x, uint256 y) external pure returns (uint256, uint256) {
        (x, y) = c ? (y, x) : (x, y);
        return (x, y);
    }
    function condSwapState(bool c, uint256 x, uint256 y) external returns (uint256, uint256) {
        a = x; b = y;
        (a, b) = c ? (b, a) : (a, b);
        return (a, b);
    }
    function condSwapParen(bool c, uint256 x, uint256 y) external pure returns (uint256, uint256) {
        (x, y) = (c ? (y, x) : (x, y));
        return (x, y);
    }
    function swapLocal(uint256 x, uint256 y) external pure returns (uint256, uint256) { (x, y) = (y, x); return (x, y); }
    function swapState(uint256 x, uint256 y) external returns (uint256, uint256) { a = x; b = y; (a, b) = (b, a); return (a, b); }
    function swapArr(uint256 x, uint256 y) external returns (uint256, uint256) { arr[0] = x; arr[1] = y; (arr[0], arr[1]) = (arr[1], arr[0]); return (arr[0], arr[1]); }
    function swapStruct(uint256 x, uint256 y) external returns (uint256, uint256) { s.x = x; s.y = y; (s.x, s.y) = (s.y, s.x); return (s.x, s.y); }
    function swapMap(uint256 x, uint256 y) external returns (uint256, uint256) { m[1] = x; m[2] = y; (m[1], m[2]) = (m[2], m[1]); return (m[1], m[2]); }
    function swapMem(uint256 x, uint256 y) external pure returns (uint256, uint256) { uint256[] memory v = new uint256[](2); v[0] = x; v[1] = y; (v[0], v[1]) = (v[1], v[0]); return (v[0], v[1]); }
    function rot3(uint256 x, uint256 y, uint256 z) external pure returns (uint256, uint256, uint256) { (x, y, z) = (y, z, x); return (x, y, z); }
    function nested(uint256 x, uint256 y, uint256 z) external pure returns (uint256, uint256, uint256) { ((x, y), z) = ((z, x), y); return (x, y, z); }
    function partialT() external pure returns (uint256, uint256) { uint256 x = 1; uint256 y = 2; (x, ) = two(); (, y) = two(); return (x, y); }
    function fromDecode(bytes memory d) external pure returns (uint256, uint256) { uint256 x; uint256 y; (x, y) = abi.decode(d, (uint256, uint256)); return (x, y); }
    function idxSide() external returns (uint256, uint256, uint256) { uint256 i = 0; (arr[i++], arr[i++]) = (5, 6); return (arr[0], arr[1], i); }
    function selfRef(uint256 x, uint256 y) external returns (uint256, uint256, uint256) { arr[0] = x; arr[1] = y; uint256 i = 0; (arr[i], i) = (arr[i] + 10, 1); return (arr[0], arr[1], i); }
    function condSide(uint256 x, uint256 y) external pure returns (uint256, uint256, uint256) { uint256 n = 0; (x, y) = (n++ == 0) ? (y, x) : (x, y); return (x, y, n); }
    function fromPtr() external pure returns (uint256, uint256) { function() internal pure returns (uint256, uint256) f = two; uint256 x; uint256 y; (x, y) = f(); return (y, x); }
    function condCalls(bool c) external pure returns (uint256, uint256) { uint256 x; uint256 y; (x, y) = c ? two() : (uint256(1), uint256(2)); return (x, y); }
    function mixed() external pure returns (uint256, int256, bytes32) { uint256 x; int256 y; bytes32 z; uint8 p = 200; int8 q = -3; (x, y, z) = (p, q, "ab"); return (x, y, z); }
    function strSwap() external returns (string memory, string memory) { s1 = "one"; s2 = "twotwo"; (s1, s2) = (s2, s1); return (s1, s2); }
    function dynSwap() external returns (uint256, uint256, uint256, uint256) { delete d1; delete d2; d1.push(1); d2.push(2); d2.push(3); (d1, d2) = (d2, d1); return (d1.length, d2.length, d1[0], d2[0]); }
    function condSwap3(uint256 k, uint256 x, uint256 y, uint256 z) external pure returns (uint256, uint256, uint256) {
        (x, y, z) = k == 0 ? (y, z, x) : k == 1 ? (z, x, y) : (x, y, z);
        return (x, y, z);
    }
    function condSwapMem(bool c, uint256 x, uint256 y) external pure returns (uint256, uint256) {
        uint256[] memory v = new uint256[](2); v[0] = x; v[1] = y;
        (v[0], v[1]) = c ? (v[1], v[0]) : (v[0], v[1]);
        return (v[0], v[1]);
    }
}
