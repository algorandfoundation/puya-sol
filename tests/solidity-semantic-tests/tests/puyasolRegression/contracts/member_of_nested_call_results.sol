// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

struct Pair { uint256 v; uint256 w; }

library PairResults {
    function next(uint256 i) internal pure returns (Pair memory) {
        return Pair(i + 1, 7);
    }
}

// A member, an element or the length of a call's result, where the call's argument is again taken from a call's
// result, 24 levels deep. Each function returns a memory object it builds in one expression.
contract NestedCallResults {
    struct One { uint256 v; uint256 w; }
    struct Inner { uint256 v; }
    struct Outer { Inner inner; uint256 w; }

    function one(uint256 i) internal pure returns (One memory) {
        return One(i + 1, 7);
    }

    function wrap(Inner memory i) internal pure returns (Outer memory) {
        return Outer(Inner(i.v + 1), 7);
    }

    function bump(One memory o) internal pure returns (One memory) {
        return One(o.v + 1, 7);
    }

    function pair(uint256 i) internal pure returns (uint256[2] memory) {
        return [i + 1, 7];
    }

    function list(uint256 i) internal pure returns (uint256[] memory r) {
        r = new uint256[](2);
        r[0] = i + 1;
    }

    function text(uint256 i) internal pure returns (string memory) {
        return i % 2 == 0 ? "abc" : "ab";
    }

    function flat(uint256 x) external pure returns (uint256) {
        return one(one(one(one(one(one(one(one(one(one(one(one(one(one(one(one(one(one(one(one(one(one(one(one(x).v).v).v).v).v).v).v).v).v).v).v).v).v).v).v).v).v).v).v).v).v).v).v).v;
    }

    function nested(uint256 x) external pure returns (uint256) {
        Inner memory s = Inner(x);
        return wrap(wrap(wrap(wrap(wrap(wrap(wrap(wrap(wrap(wrap(wrap(wrap(wrap(wrap(wrap(wrap(wrap(wrap(wrap(wrap(wrap(wrap(wrap(wrap(s).inner).inner).inner).inner).inner).inner).inner).inner).inner).inner).inner).inner).inner).inner).inner).inner).inner).inner).inner).inner).inner).inner).inner).inner.v;
    }

    function structArgument(uint256 x) external pure returns (uint256) {
        return bump(One(bump(One(bump(One(bump(One(bump(One(bump(One(bump(One(bump(One(bump(One(bump(One(bump(One(bump(One(bump(One(bump(One(bump(One(bump(One(bump(One(bump(One(bump(One(bump(One(bump(One(bump(One(bump(One(bump(One(x, 7)).v, 7)).v, 7)).v, 7)).v, 7)).v, 7)).v, 7)).v, 7)).v, 7)).v, 7)).v, 7)).v, 7)).v, 7)).v, 7)).v, 7)).v, 7)).v, 7)).v, 7)).v, 7)).v, 7)).v, 7)).v, 7)).v, 7)).v, 7)).v;
    }

    function fixedElement(uint256 x) external pure returns (uint256) {
        return pair(pair(pair(pair(pair(pair(pair(pair(pair(pair(pair(pair(pair(pair(pair(pair(pair(pair(pair(pair(pair(pair(pair(pair(x)[0])[0])[0])[0])[0])[0])[0])[0])[0])[0])[0])[0])[0])[0])[0])[0])[0])[0])[0])[0])[0])[0])[0])[0];
    }

    function dynamicElement(uint256 x) external pure returns (uint256) {
        return list(list(list(list(list(list(list(list(list(list(list(list(list(list(list(list(list(list(list(list(list(list(list(list(x)[0])[0])[0])[0])[0])[0])[0])[0])[0])[0])[0])[0])[0])[0])[0])[0])[0])[0])[0])[0])[0])[0])[0])[0];
    }

    function textLength(uint256 x) external pure returns (uint256) {
        return bytes(text(bytes(text(bytes(text(bytes(text(bytes(text(bytes(text(bytes(text(bytes(text(bytes(text(bytes(text(bytes(text(bytes(text(bytes(text(bytes(text(bytes(text(bytes(text(bytes(text(bytes(text(bytes(text(bytes(text(bytes(text(bytes(text(bytes(text(bytes(text(x)).length)).length)).length)).length)).length)).length)).length)).length)).length)).length)).length)).length)).length)).length)).length)).length)).length)).length)).length)).length)).length)).length)).length)).length;
    }

    function throughLibrary(uint256 x) external pure returns (uint256) {
        return PairResults.next(PairResults.next(PairResults.next(PairResults.next(PairResults.next(PairResults.next(PairResults.next(PairResults.next(PairResults.next(PairResults.next(PairResults.next(PairResults.next(PairResults.next(PairResults.next(PairResults.next(PairResults.next(PairResults.next(PairResults.next(PairResults.next(PairResults.next(PairResults.next(PairResults.next(PairResults.next(PairResults.next(x).v).v).v).v).v).v).v).v).v).v).v).v).v).v).v).v).v).v).v).v).v).v).v).v;
    }

    function throughPointer(uint256 x) external pure returns (uint256) {
        function(uint256) internal pure returns (One memory) p = one;
        return p(p(p(p(p(p(p(p(p(p(p(p(p(p(p(p(p(p(p(p(p(p(p(p(x).v).v).v).v).v).v).v).v).v).v).v).v).v).v).v).v).v).v).v).v).v).v).v).v;
    }

    function throughAssignment(uint256 x) external pure returns (uint256) {
        One memory a;
        return (a = one((a = one((a = one((a = one((a = one((a = one((a = one((a = one((a = one((a = one((a = one((a = one((a = one((a = one((a = one((a = one((a = one((a = one((a = one((a = one((a = one((a = one((a = one((a = one(x)).v)).v)).v)).v)).v)).v)).v)).v)).v)).v)).v)).v)).v)).v)).v)).v)).v)).v)).v)).v)).v)).v)).v)).v;
    }

    function throughConditional(uint256 x) external pure returns (uint256) {
        One memory b = One(100, 9);
        return (x > 1 ? one((x > 1 ? one((x > 1 ? one((x > 1 ? one((x > 1 ? one((x > 1 ? one((x > 1 ? one((x > 1 ? one((x > 1 ? one((x > 1 ? one((x > 1 ? one((x > 1 ? one((x > 1 ? one((x > 1 ? one((x > 1 ? one((x > 1 ? one((x > 1 ? one((x > 1 ? one((x > 1 ? one((x > 1 ? one((x > 1 ? one((x > 1 ? one((x > 1 ? one((x > 1 ? one(x) : b).v) : b).v) : b).v) : b).v) : b).v) : b).v) : b).v) : b).v) : b).v) : b).v) : b).v) : b).v) : b).v) : b).v) : b).v) : b).v) : b).v) : b).v) : b).v) : b).v) : b).v) : b).v) : b).v) : b).v;
    }
}
