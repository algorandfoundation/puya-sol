// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// Modifiers on internal functions that return storage pointers (named and unnamed), a storage pointer beside a value,
// a calldata slice, a memory array and a function pointer, and a storage pointer under a placeholder run twice.
contract ModifiersOverReferenceReturns {
    struct S { uint256 a; uint256 b; }
    S s1; S s2; uint256[] arr;
    uint256 public t;
    modifier m() { t += 1; _; t += 10; }
    modifier twice() { _; _; }
    function setup() public { s1 = S(1, 2); s2 = S(3, 4); delete arr; arr.push(7); arr.push(8); arr.push(9); t = 0; }
    function pickS(bool b) internal m returns (S storage r) { r = b ? s1 : s2; }
    function pickS2(bool b) internal m returns (S storage) { if (b) return s1; return s2; }
    function pickArr() internal m returns (uint256[] storage r) { r = arr; }
    function both(bool b) internal m returns (uint256 x, S storage r) { x = 5; r = b ? s1 : s2; }
    function cdSlice(uint256[] calldata a) internal m returns (uint256[] calldata r) { r = a[1:]; }
    function memArr(uint256 n) internal m returns (uint256[] memory r) { r = new uint256[](n); r[0] = 42; }
    function fnPtr(bool b) internal m returns (function(uint256) internal pure returns (uint256) f) { f = b ? inc : dbl; }
    function inc(uint256 x) internal pure returns (uint256) { return x + 1; }
    function dbl(uint256 x) internal pure returns (uint256) { return x * 2; }

    function tS(bool b) public returns (uint256, uint256) { S storage p = pickS(b); p.a += 100; return (p.a, pickS2(!b).b); }
    function tArr() public returns (uint256) { uint256[] storage p = pickArr(); p.push(10); return p.length * 100 + arr[3]; }
    function tBoth(bool b) public returns (uint256, uint256) { (uint256 x, S storage p) = both(b); return (x, p.b); }
    function tCd(uint256[] calldata a) external returns (uint256, uint256) { uint256[] calldata r = cdSlice(a); return (r.length, r[0]); }
    function tMem() public returns (uint256, uint256) { uint256[] memory r = memArr(3); return (r.length, r[0]); }
    function tFn(bool b, uint256 x) public returns (uint256) { return fnPtr(b)(x); }
    function pickTwice(bool b) internal twice returns (S storage r) { r = b ? s1 : s2; t += 1; }
    function tTwice(bool b) public returns (uint256) { return pickTwice(b).a; }
    function vals() public view returns (uint256, uint256, uint256, uint256, uint256, uint256) { return (s1.a, s1.b, s2.a, s2.b, arr.length, t); }
}
