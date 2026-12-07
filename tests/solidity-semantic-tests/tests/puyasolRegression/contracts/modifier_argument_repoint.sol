// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

/// A modifier argument reads a parameter the function body re-points (`p = p[1:]`): the argument is evaluated
/// before the body, on the parameter as the caller passed it. The body works on a local of its own, and the
/// argument was lowered through that local, which nothing had assigned yet.
contract ModifierArgumentRepoint {
    uint256 public trace;
    struct S { uint256 a; uint256 b; }

    modifier needs(uint256 n) { require(n > 0, "empty"); _; }
    modifier needs2(uint256 n) { require(n > 0, "empty"); _; trace = trace * 10 + n; }
    modifier twice() { _; _; }

    function cdGuard(uint256[] calldata p) external needs(p.length) returns (uint256) { p = p[1:]; return p.length; }
    function cdGuard2(uint256[] calldata p) external needs(p.length) returns (uint256) { p = p[1:]; return p.length + 100; }
    function cdLink(uint256[] calldata p) external needs2(p.length) returns (uint256) { p = p[1:]; return p.length; }
    function memGuard(uint256[] memory p) public needs(p.length) returns (uint256) { p = new uint256[](7); return p.length; }
    function memLink(uint256[] memory p) public needs2(p.length) returns (uint256) { p = new uint256[](7); return p.length; }
    function structLink(S memory v) public needs2(v.a) returns (uint256) { v = S(40, 41); return v.a; }
    // The inner link's argument is evaluated again for the second run of the body.
    function twiceLink(uint256[] memory p) public twice needs2(p.length) returns (uint256) { p = new uint256[](p.length + 2); return p.length; }
}
