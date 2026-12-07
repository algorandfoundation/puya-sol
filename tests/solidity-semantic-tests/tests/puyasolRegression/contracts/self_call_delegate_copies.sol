// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// Self-calls through delegate copies.

interface IFacet { function bar() external returns (uint256); }

// A fallback dispatcher answering an interface it does not inherit.
contract Facade {
    fallback(bytes calldata) external returns (bytes memory) { return abi.encode(uint256(7)); }
    function viaInterface() external returns (uint256) { return IFacet(address(this)).bar(); }
}

contract Oracle {
    function ok() external pure returns (bool) { return true; }
}

contract GuardBase {
    Oracle public oracle;
    modifier guard() virtual { _; }
}

// The callee's authorities come from an overridden modifier, a stored
// internal pointer, and an external pointer to this contract.
contract NeedsCases is GuardBase {
    // `ext` first: `handler` would otherwise pack beside the 20-byte `oracle` (an ARC4 address is 32 bytes).
    function() external returns (uint256) ext;
    function() internal returns (bool) handler;

    constructor(Oracle o) { oracle = o; handler = check; ext = this.one; }

    modifier guard() override { require(oracle.ok()); _; }
    function check() internal returns (bool) { return oracle.ok(); }
    function one() external pure returns (uint256) { return 1; }

    function f1() external guard returns (uint256) { return 11; }
    function f2() external returns (bool) { return handler(); }
    function f3() external returns (uint256) { return ext(); }

    function t1() external returns (uint256) { return this.f1(); }
    function t2() external returns (bool) { return this.f2(); }
    function t3() external returns (uint256) { return this.f3(); }
}

// A child created by a contract, which then calls itself.
contract Child {
    uint256 public n;
    function inc() external returns (uint256) { return ++n; }
    function selfInc() external returns (uint256) { return this.inc(); }
}

contract Parent {
    Child public child;
    function make() external returns (uint256) { child = new Child(); return child.selfInc(); }
}

// --delegatable: an external pointer may point at this contract.
contract PointerCaller {
    function run(function() external returns (uint256) fp) external returns (uint256) { return fp(); }
}
