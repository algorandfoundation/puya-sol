// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

/// A `new`-created contract that itself uses `new` deploys its child's
/// real program (children compile before their creators).
contract D {
    K public k;
    function make() external returns (K) { k = new K(); return k; }
    function fee() external pure returns (uint256) { return 42; }
}

contract K {
    address public creator;
    constructor() { creator = msg.sender; }
    function ask() external view returns (uint256) { return D(creator).fee(); }
    function isCreator(address a) external view returns (bool) { return a == creator; }
}

contract NestedParent {
    D d;
    function dId() external view returns (uint256) { return uint256(bytes32(abi.encode(address(d)))); }
    K k;
    constructor() { d = new D(); }
    function s1() public returns (bool) { k = d.make(); return k.isCreator(address(d)); }
    function s2() public view returns (uint256) { return k.ask(); }
    function s3() public view returns (bool) { return k.creator() == address(d); }
}

contract Leaf3 {
    function v() external pure returns (uint256) { return 7; }
}

contract Mid2 {
    Leaf3 public c;
    function build() external { c = new Leaf3(); }
    function v() external view returns (uint256) { return c.v() + 10; }
}

contract Mid1 {
    Mid2 public b;
    function make() external { b = new Mid2(); }
    function v() external view returns (uint256) { return b.v() + 100; }
}

/// Four levels (Chain → Mid1 → Mid2 → Leaf3). Every escrow is funded between
/// steps: `new` funds a child with a flat amount from its own escrow.
contract Chain {
    Mid1 a;
    constructor() { a = new Mid1(); }
    function step1() external { a.make(); }
    function step2() external { a.b().build(); }
    function run() external view returns (uint256) { return a.v() + 1000; }
    function aId() external view returns (uint256) { return uint256(bytes32(abi.encode(address(a)))); }
    function bId() external view returns (uint256) { return uint256(bytes32(abi.encode(address(a.b())))); }
}
