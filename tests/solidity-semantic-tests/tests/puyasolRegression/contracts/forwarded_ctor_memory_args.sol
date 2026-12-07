// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// A memory argument forwarded to a base constructor is one object.

contract B0 { constructor(uint256[] memory a) { a[1] = 444; } }
contract K1 is B0 {
    uint256 public got;
    constructor(uint256[] memory a) B0(a) { got = a[1] + a.length; }
}
struct Pt { uint256 q; uint256 r; }
contract B1 { constructor(Pt memory p) { p.r = 55; } }
contract K2 is B1 {
    uint256 public got;
    constructor(Pt memory p) B1(p) { got = p.r * 10 + p.q; }
}
contract Fac {
    function make() external returns (uint256) {
        uint256[] memory a = new uint256[](3);
        return new K1(a).got();
    }
}
