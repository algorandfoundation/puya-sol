// SPDX-License-Identifier: MIT
pragma solidity ^0.8.28;

contract DiscardedStorageReferences {
    struct S { uint256 a; mapping(address => bool) m; }
    struct T { uint256 x; S inner; }
    struct P { uint256 a; uint256 b; }

    mapping(uint256 => S) s;
    mapping(uint256 => mapping(uint256 => uint256)) mm;
    mapping(uint256 => uint256)[] am;
    mapping(uint256 => uint256)[2] fam;
    S[] arr;
    S[2] farr;
    S[][] aa;
    S one;
    T t;
    T[] tarr;
    P[] parr;
    uint256[] big;
    uint256[][] nested;
    bytes blob;
    uint256 public n;

    constructor() {
        arr.push(); arr.push(); am.push(); tarr.push(); parr.push(); aa.push(); aa[0].push();
        nested.push(); nested.push();
    }

    function g() internal returns (uint256) { return ++n; }
    function boom() internal pure returns (uint256) { revert("boom"); }
    function h(uint256 i) internal returns (S storage) { ++n; return s[i]; }
    function reset() external { n = 0; }
    function fill(uint256 count) external { for (uint256 i; i < count; ++i) big.push(i); }

    // The reference alone: nothing is read, so a type that has no value is fine.
    function plain(uint256 i) external view returns (uint256) {
        s[i]; (s[i]); one; s[i].m; mm[i]; t; t.inner; arr; farr; am; fam; tarr; aa; blob; return 7;
    }
    // An index is still checked.
    function element(uint256 i) external view returns (uint256) { arr[i]; return 7; }
    function fixedElement(uint256 i) external view returns (uint256) { farr[i]; fam[i]; return 7; }
    function mappingElement(uint256 i) external view returns (uint256) { am[i]; return 7; }
    function nestedMember(uint256 i) external view returns (uint256) { tarr[i].inner; return 7; }
    function plainStruct(uint256 i) external view returns (uint256) { parr[i]; return 7; }
    function twoIndexes(uint256 i, uint256 j) external view returns (uint256) { aa[i][j]; return 7; }
    // What the path runs still runs.
    function keyCall() external returns (uint256) { s[g()]; return n; }
    function indexCall() external returns (uint256) { arr[g()]; return n; }
    function keyReverts() external returns (uint256) { s[boom()]; return 7; }
    // In a tuple, part by part and in order.
    function tupleThenCall(uint256 i) external returns (uint256) { (arr[i], g()); return n; }
    function tupleThenRevert(uint256 i) external returns (uint256) { (arr[i], boom()); return 7; }
    // Only the taken branch.
    function branch(bool c, uint256 i, uint256 j) external view returns (uint256) { c ? arr[i] : arr[j]; return 7; }
    function branchCalls(bool c) external returns (uint256) { c ? s[g()] : s[g() + g()]; return n; }
    function branchTuples(bool c, uint256 i, uint256 j) external returns (uint256) {
        c ? (arr[i], g()) : (arr[j], g() + g()); return n;
    }
    // A for header.
    function loop(uint256 i) external returns (uint256) { for (arr[i]; n < 2; s[g()]) {} return n; }
    // A call result and a pointer.
    function callResult(uint256 i) external returns (uint256) { h(i).m; return n; }
    function pointer(uint256 i) external view returns (uint256) { S storage x = s[i]; x.m; x; return 7; }
    // An array of any length: it is not copied out.
    function wholeArray() external view returns (uint256) { big; return big.length; }
    // A member that is not called: what it is taken from runs once.
    function uncalledMember(uint256 i) external returns (uint256) { aa[g() - i].pop; return n; }
    function uncalledMemberOnce() external returns (uint256) { nested[g() - 1].pop; return n; }
}
