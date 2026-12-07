// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

/// A free or internal library function that re-points a reference parameter (`a = new uint256[](7)`, `a = b`):
/// the caller's variable must keep its own reference. The parameter is a mutable value Puya hands back to the
/// caller, so the callee has to work on a local of its own, as contract functions already do.
struct S { uint256 x; }
function freeMem(uint256[] memory a) pure returns (uint256) { a = new uint256[](7); return a.length; }
function freeStruct(S memory v) pure returns (uint256) { v = S(40); return v.x; }
function freeCd(uint256[] calldata a, uint256[] calldata b) pure returns (uint256) { a = b; return a.length; }
function freeTwice(uint256[] memory a) pure returns (uint256) { a = new uint256[](2); a = new uint256[](4); return a.length; }

library L {
    function libCd(uint256[] calldata a, uint256[] calldata b) internal pure returns (uint256) { a = b; return a.length; }
    function libMem(uint256[] memory a) internal pure returns (uint256) { a = new uint256[](7); return a.length; }
    function libNoReturn(uint256[] memory a) internal pure { a = new uint256[](9); }
    function libWrite(uint256[] memory a) internal pure returns (uint256) { a[0] = 11; a = new uint256[](3); a[0] = 22; return a[0]; }
}

contract RepointParameterCallee {
    function viaFreeMem(uint256[] memory a) public pure returns (uint256) { uint256 inner = freeMem(a); return inner * 10 + a.length; }
    function viaFreeStruct(S memory v) public pure returns (uint256) { uint256 inner = freeStruct(v); return inner * 100 + v.x; }
    function viaFreeCd(uint256[] calldata a, uint256[] calldata b) external pure returns (uint256) { uint256 inner = freeCd(a, b); return inner * 10 + a.length; }
    function viaFreeTwice(uint256[] memory a) public pure returns (uint256) { uint256 inner = freeTwice(a); return inner * 10 + a.length; }
    function viaLibCd(uint256[] calldata a, uint256[] calldata b) external pure returns (uint256) { uint256 inner = L.libCd(a, b); return inner * 10 + a.length; }
    function viaLibMem(uint256[] memory a) public pure returns (uint256) { uint256 inner = L.libMem(a); return inner * 10 + a.length; }
    function viaLibNoReturn(uint256[] memory a) public pure returns (uint256) { L.libNoReturn(a); return a.length; }
    // A write before the re-pointing reaches the caller's array; one after it does not.
    function viaLibWrite(uint256[] memory a) public pure returns (uint256) { uint256 inner = L.libWrite(a); return inner * 100 + a[0]; }
    function inMem(uint256[] memory a) internal pure returns (uint256) { a = new uint256[](7); return a.length; }
    function viaInMem(uint256[] memory a) public pure returns (uint256) { uint256 inner = inMem(a); return inner * 10 + a.length; }
}
