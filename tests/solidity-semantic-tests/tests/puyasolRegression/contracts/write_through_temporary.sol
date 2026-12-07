// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

// A write whose base is a temporary: the result of a call or a struct constructor.

struct Pair { uint256 a; uint256 b; }
struct Bag { uint256 a; uint256[] xs; }
struct Nested { Pair p; uint256 z; }
struct Holder { Pair p; uint256[] xs; }

contract TemporarySource {
    uint256 public served;

    function pair(uint256 a) external returns (Pair memory) { served++; return Pair(a, a + 1); }
    function list(uint256 n) external returns (uint256[] memory) { served++; return new uint256[](n); }
    function triple() external returns (uint256[3] memory r) { served++; r[0] = 1; }
    function bag() external returns (Bag memory r) { served++; r.a = 3; r.xs = new uint256[](2); }
    function nested() external returns (Nested memory r) { served++; r.p = Pair(1, 2); r.z = 3; }
    function text() external returns (bytes memory) { served++; return hex"0102"; }
}

contract WriteThroughTemporary {
    Pair stored;
    uint256 calls;
    uint256 trace;

    constructor() { stored = Pair(10, 20); }

    function fresh() internal returns (Pair memory) { calls++; trace = trace * 10 + 1; return stored; }
    function freshList() internal returns (uint256[] memory) { calls++; trace = trace * 10 + 1; return new uint256[](2); }
    function freshTriple() internal returns (uint256[3] memory r) { calls++; r[0] = 1; }
    function freshNested() internal returns (Nested memory n) { calls++; n.p = stored; }
    function freshBytes() internal returns (bytes memory) { calls++; return new bytes(2); }
    function value() internal returns (uint256) { trace = trace * 10 + 2; return 5; }
    function index() internal returns (uint256) { trace = trace * 10 + 3; return 1; }

    // The result of an internal call.
    function internalMember() external returns (uint256, uint256, uint256) { fresh().a = 5; return (stored.a, stored.b, calls); }
    function internalNestedMember() external returns (uint256, uint256) { freshNested().p.a = 5; return (stored.a, calls); }
    function internalElement() external returns (uint256) { freshList()[1] = 5; return calls; }
    function internalElementOutOfRange() external returns (uint256) { freshList()[2] = 5; return calls; }
    function internalFixedElement() external returns (uint256) { freshTriple()[2] = 5; return calls; }
    function internalByte() external returns (uint256) { freshBytes()[1] = 0x07; return calls; }
    function internalCompound() external returns (uint256, uint256) { fresh().a += 1; return (stored.a, calls); }
    function internalIncrement() external returns (uint256, uint256) { fresh().a++; return (stored.a, calls); }
    function internalDelete() external returns (uint256, uint256) { delete fresh().a; return (stored.a, calls); }
    function internalAssignedValue() external returns (uint256, uint256) { uint256 v = (fresh().a = 5); return (v, calls); }
    function internalCompoundValue() external returns (uint256, uint256) { uint256 v = (fresh().a += 3); return (v, calls); }
    function internalOrder() external returns (uint256) { trace = 0; fresh().a = value(); return trace; }
    function internalElementOrder() external returns (uint256) { trace = 0; freshList()[index()] = value(); return trace; }
    function internalReferenceMember() external returns (uint256, uint256, uint256) {
        Pair memory y = Pair(7, 8);
        freshNested().p = y;
        return (stored.a, y.a, calls);
    }

    // The result of an external call.
    function selfPair() external view returns (Pair memory) { return stored; }
    function selfMember() external view returns (uint256, uint256) { this.selfPair().a = 5; return (stored.a, stored.b); }
    function externalMember(TemporarySource s) external returns (uint256) { s.pair(4).b = 9; return s.served(); }
    function externalNestedMember(TemporarySource s) external returns (uint256) { s.nested().p.a = 5; return s.served(); }
    function externalElement(TemporarySource s) external returns (uint256) { s.list(2)[1] = 5; return s.served(); }
    function externalElementOutOfRange(TemporarySource s) external returns (uint256) { s.list(2)[2] = 5; return s.served(); }
    function externalFixedElement(TemporarySource s) external returns (uint256) { s.triple()[2] = 5; return s.served(); }
    function externalByte(TemporarySource s) external returns (uint256) { s.text()[1] = 0x07; return s.served(); }
    function externalInnerElement(TemporarySource s) external returns (uint256) { s.bag().xs[1] = 6; return s.served(); }
    function externalInnerElementOutOfRange(TemporarySource s) external returns (uint256) { s.bag().xs[2] = 6; return s.served(); }
    function externalCompound(TemporarySource s) external returns (uint256, uint256) { uint256 v = (s.pair(4).a += 3); return (v, s.served()); }
    function externalIncrement(TemporarySource s) external returns (uint256) { s.pair(4).a++; return s.served(); }
    function externalDelete(TemporarySource s) external returns (uint256) { delete s.pair(4).a; return s.served(); }
    function externalAssignedValue(TemporarySource s) external returns (uint256, uint256) { uint256 v = (s.pair(4).b = 9); return (v, s.served()); }
    function externalOrder(TemporarySource s) external returns (uint256) { trace = 0; s.pair(index()).a = value(); return trace; }
    function externalReferenceMember(TemporarySource s) external returns (uint256, uint256) {
        Pair memory y = Pair(7, 8);
        s.nested().p = y;
        return (y.a, s.served());
    }

    // A struct constructor and an allocation.
    function constructorAlias() external pure returns (uint256, uint256) {
        Pair memory x = Pair(1, 2);
        Holder(x, new uint256[](1)).p.a = 77;
        return (x.a, x.b);
    }
    function constructorFresh() external pure returns (uint256, uint256) {
        Pair memory x = Pair(1, 2);
        Pair(x.a, x.b).a = 77;
        return (x.a, x.b);
    }
    function constructorElement() external pure returns (uint256) {
        uint256[] memory xs = new uint256[](2);
        Bag(1, xs).xs[1] = 8;
        return xs[1];
    }
    function allocationElement() external pure returns (uint256) { (new uint256[](2))[1] = 5; return 1; }
    function allocationElementOutOfRange() external pure returns (uint256) { (new uint256[](2))[2] = 5; return 1; }
}
