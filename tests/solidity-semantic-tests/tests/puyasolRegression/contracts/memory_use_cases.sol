// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// One contract per rule of the memory analysis, so that nothing in one contract decides for another.

struct Pair { uint256 a; uint256 b; }
struct Holder { Pair p; uint256[] list; }

// Assembly after the body reaches the returned object by address: the frame observes memory.
contract AssemblyByAddressAfterBody {
    modifier poke() { _; assembly { mstore(sub(mload(0x40), 0x40), 77) } }
    function f() external poke returns (Pair memory) { Pair memory l = Pair(1, 2); return l; }
}

// Assembly after the body names the object: in the modifier, and in a helper the modifier calls.
contract AssemblyByNameAfterBody {
    modifier poke(Pair memory p) { _; assembly { mstore(p, 77) } }
    modifier viaHelper(Pair memory p) { _; set(p); }
    function set(Pair memory q) internal pure { assembly { mstore(add(q, 32), 88) } }
    function f(Pair memory x) external poke(x) returns (Pair memory) { return x; }
    function g(Pair memory x) external viaHelper(x) returns (Pair memory) { return x; }
}

// A struct built from a variable and consumed in the same expression; a later operand writes the variable.
contract StructBuiltInPlace {
    function sum(Holder memory h, uint256 k) internal pure returns (uint256) { return h.p.a * 100 + k; }
    function encoded(Pair memory p) external pure returns (uint256) {
        (Holder memory h, uint256 k) = abi.decode(abi.encode(Holder(p, new uint256[](0)), p.a = 5), (Holder, uint256));
        return h.p.a * 100 + k;
    }
    function lent(Pair memory p) external pure returns (uint256) { return sum(Holder(p, new uint256[](0)), p.a = 5); }
}

// An assignment used as a value whose right side is a new object: lent to a helper that writes.
contract AssignmentAsArgument {
    function set(Pair memory q) internal pure { q.a = 77; }
    function f(uint256 v) external pure returns (uint256) { Pair memory a; set(a = Pair(v, 2)); return a.a; }
}

// The same, written through directly.
contract AssignmentAsWriteBase {
    function f(uint256 v) external pure returns (uint256) { Pair memory a; (a = Pair(v, 2)).a = 77; return a.a; }
}

// A member and an element of what a conditional selects, lent to a helper that writes.
contract PartOfConditional {
    function set(Pair memory q) internal pure { q.a = 77; }
    function f(Holder memory h, Holder memory k) external pure returns (uint256, uint256) {
        set((h.p.a < 100 ? h : k).p);
        return (h.p.a, k.p.a);
    }
    function g(Pair[] memory xs, Pair[] memory ys) external pure returns (uint256, uint256) {
        set((xs[0].a < 100 ? xs : ys)[0]);
        return (xs[0].a, ys[0].a);
    }
}

// A member of a struct built in place, lent to a helper that writes.
contract PartOfBuiltStruct {
    function set(Pair memory q) internal pure { q.a = 77; }
    function f(Pair memory p) external pure returns (uint256) { set(Holder(p, new uint256[](0)).p); return p.a; }
}

// A base constructor's argument: the base writes through its parameter, the derived constructor reads its own.
contract BaseConstructorArgumentBase {
    uint256 public inBase;
    constructor(Pair memory p) { p.a = 5; inBase = p.a; }
}
contract BaseConstructorArgument is BaseConstructorArgumentBase {
    uint256 public inDerived;
    constructor(Pair memory x) BaseConstructorArgumentBase(x) { inDerived = x.a; }
}

// An indirect call whose candidates would be held differently: one is also called with a variable and writes.
contract IndirectCallCandidates {
    function reads(Pair memory p) internal pure returns (uint256) { return p.a; }
    function writes(Pair memory p) internal pure returns (uint256) { p.a = 77; return p.b; }
    function f(Pair memory y, bool w) external pure returns (uint256, uint256, uint256) {
        function(Pair memory) internal pure returns (uint256) fn = w ? writes : reads;
        uint256 r = fn(Pair(3, 4));
        uint256 s = writes(y);
        return (r, s, y.a);
    }
}
