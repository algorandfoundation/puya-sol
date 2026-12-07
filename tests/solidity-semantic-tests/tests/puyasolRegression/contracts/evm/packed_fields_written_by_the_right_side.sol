// SPDX-License-Identifier: MIT
pragma solidity ^0.8.24;

// An assignment to a packed field whose right side writes a neighbour field of the same word: state variables, a
// struct, a mapping entry, packed array elements, transient variables, a tuple and a nested assignment.
contract PackedFieldsWrittenByTheRightSide {
    uint128 a; uint128 b;                 // one slot
    struct P { uint64 x; uint64 y; uint128 z; }
    P p;
    mapping(uint256 => P) mp;
    uint128[] arr;
    uint128 transient ta; uint128 transient tb;
    function g() internal returns (uint128) { b = 5; return 7; }
    function f1() external returns (uint256, uint256) { a = g(); return (a, b); }
    function f2() external returns (uint256, uint256) { a = 1; b = 2; a += g(); return (a, b); }
    function gp() internal returns (uint64) { p.y = 9; return 3; }
    function f3() external returns (uint256, uint256, uint256) { p.z = 4; p.x = gp(); return (p.x, p.y, p.z); }
    function gm(uint256 k) internal returns (uint64) { mp[k].y = 9; return 3; }
    function f4(uint256 k) external returns (uint256, uint256, uint256) { mp[k].z = 4; mp[k].x = gm(k); return (mp[k].x, mp[k].y, mp[k].z); }
    function ga() internal returns (uint128) { arr[1] = 8; return 6; }
    function f5() external returns (uint256, uint256) { arr.push(0); arr.push(0); arr[0] = ga(); return (arr[0], arr[1]); }
    function gt() internal returns (uint128) { tb = 5; return 7; }
    function f6() external returns (uint256, uint256) { ta = gt(); return (ta, tb); }
    function f7() external returns (uint256, uint256) { (a, b) = (g(), 11); return (a, b); }
    function f8() external returns (uint256, uint256) { a = 0; b = 0; a = (b = 3) + 1; return (a, b); }
}
