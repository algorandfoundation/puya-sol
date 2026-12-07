// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// The order of state initializers, base constructor arguments and constructor bodies in a diamond, with arguments
// given in the inheritance list and in a constructor header, a base constructor with a modifier and an early return,
// and immutables.
contract Log {
    uint256[] public log;
    function mark(uint256 v) internal returns (uint256) { log.push(v); return v; }
    function all() public view returns (uint256[] memory) { return log; }
}
contract A is Log {
    uint256 public a = mark(1);
    uint256 public immutable ia;
    uint256 public immutable ib = 5;
    modifier wrap() { mark(51); _; mark(52); }
    constructor(uint256 x) wrap { mark(100 + x); ia = x; if (x > 0) return; mark(999); }
}
contract B is A {
    uint256 public b = mark(2);
    constructor(uint256 y) A(mark(10 + y)) { mark(200 + y); }
}
abstract contract C is A {
    uint256 public c = mark(3);
    uint256 public cc;
    constructor(uint256 z) { mark(300 + z); cc = a + ia; }
}
contract ConstructorScheduleDiamond is B, C {
    uint256 public d = mark(4);
    uint256 public e = d + a + b + c;
    constructor() B(mark(20)) C(mark(30)) { mark(400); }
    function vals() public view returns (uint256, uint256, uint256, uint256, uint256, uint256, uint256, uint256) { return (a, b, c, d, e, ia, ib, cc); }
}
