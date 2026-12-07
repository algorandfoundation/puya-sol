// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

/// A reference stored into an object that is reached through a call's result: the object the call's argument
/// refers to holds it afterwards.
contract ReferenceStoreThroughCall {
    struct Pair {
        uint256 a;
        uint256 b;
    }

    struct Holder {
        Pair p;
        uint256[] list;
    }

    function same(Holder memory v) internal pure returns (Holder memory) {
        return v;
    }

    function sameList(Pair[] memory v) internal pure returns (Pair[] memory) {
        return v;
    }

    function inner(Holder[] memory v) internal pure returns (Holder memory) {
        return v[0];
    }

    function thenSource(Holder memory h, Pair memory y) external pure returns (uint256, uint256) {
        same(h).p = y;
        y.a = 77;
        return (h.p.a, y.a);
    }

    function thenHolder(Holder memory h, Pair memory y) external pure returns (uint256, uint256) {
        same(h).p = y;
        h.p.a = 88;
        return (h.p.a, y.a);
    }

    function element(Pair[] memory xs, Pair memory y) external pure returns (uint256, uint256) {
        sameList(xs)[0] = y;
        y.a = 77;
        return (xs[0].a, y.a);
    }

    function nestedCalls(Holder memory h, Pair memory y) external pure returns (uint256, uint256) {
        same(same(h)).p = y;
        y.a = 77;
        return (h.p.a, y.a);
    }

    function partOfArgument(Holder[] memory hs, Pair memory y) external pure returns (uint256, uint256) {
        inner(hs).p = y;
        y.a = 77;
        return (hs[0].p.a, y.a);
    }

    function localHolder(Pair memory x, Pair memory y) external pure returns (uint256, uint256) {
        Holder memory h = Holder(x, new uint256[](1));
        same(h).p = y;
        y.b = 66;
        return (h.p.b, x.b);
    }

    function direct(Holder memory h, Pair memory y) external pure returns (uint256, uint256) {
        h.p = y;
        y.a = 77;
        return (h.p.a, y.a);
    }

    function conditional(Holder memory h, Holder memory k, Pair memory y) external pure returns (uint256, uint256, uint256) {
        (h.p.a > 100 ? k : h).p = y;
        y.a = 77;
        return (h.p.a, k.p.a, y.a);
    }
}
