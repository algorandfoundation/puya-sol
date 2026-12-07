// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// Calldata parameters are validated when they are read: a dirty element that is never read is accepted, a read one
// reverts, a use of the whole value validates everything, truncated and oversized inputs revert.
enum Color { Red, Green, Blue }
struct T { bool x; string y; }
struct S { uint8 a; bytes b; int32[] c; T t; Color k; }
contract CalldataParameterValidation {
    function a(uint8[] calldata x) external pure returns (uint256) { return x.length; }
    function b(uint8[] calldata x, uint256 i) external pure returns (uint8) { return x[i]; }
    function c(uint8[] calldata x) external pure returns (uint256) { uint8[] memory m = x; return m.length; }
    function d(bytes calldata x) external pure returns (uint256) { return x.length; }
    function e(S calldata s) external pure returns (uint8) { return s.a; }
    function f(S calldata s) external pure returns (uint256) { return s.c.length; }
    function f2(S calldata s) external pure returns (bytes32) { return keccak256(abi.encode(s)); }
    function g(string[] calldata x, uint256 i) external pure returns (uint256) { return bytes(x[i]).length; }
    function h(uint256[2][] calldata x, uint256 i) external pure returns (uint256) { return x[i][1]; }
    function k(bool flag, address who) external pure returns (bool, address) { return (flag, who); }
    function m(bytes4 sel, int16 v, Color col) external pure returns (bytes4, int16, Color) { return (sel, v, col); }
    function n(bytes calldata x, uint256 i, uint256 j) external pure returns (bytes memory) { return x[i:j]; }
}
