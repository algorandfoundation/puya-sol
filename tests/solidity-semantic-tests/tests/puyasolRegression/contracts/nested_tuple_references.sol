// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

/// References bound through a tuple inside a tuple: each target refers to the object at its own position.
contract NestedTupleReferences {
    struct Pair {
        uint256 a;
        uint256 b;
    }

    uint256[] one;
    uint256[] two;

    modifier bump(Pair memory p) {
        _;
        p.a = 77;
    }

    function swapped(Pair memory u, Pair memory v) internal pure returns (Pair memory, Pair memory) {
        return (v, u);
    }

    function same(Pair memory v) internal pure returns (Pair memory) {
        return v;
    }

    function left(Pair memory x, Pair memory y) external pure returns (uint256, uint256, uint256) {
        Pair memory l;
        Pair memory m;
        uint256 k;
        ((l, m), k) = ((y, x), 1);
        m.a = 77;
        l.b = 88;
        return (x.a, y.b, k);
    }

    function right(Pair memory x, Pair memory y) external pure returns (uint256, uint256, uint256) {
        Pair memory l;
        Pair memory m;
        uint256 k;
        (k, (l, m)) = (1, (y, x));
        m.a = 77;
        l.b = 88;
        return (x.a, y.b, k);
    }

    function deep(Pair memory x, Pair memory y) external pure returns (uint256, uint256, uint256) {
        Pair memory l;
        Pair memory m;
        uint256 k;
        uint256 j;
        (((l, k), m), j) = (((y, 1), x), 2);
        m.a = 77;
        l.b = 88;
        return (x.a, y.b, k + j);
    }

    function fromCall(Pair memory x, Pair memory y) external pure returns (uint256, uint256, uint256) {
        Pair memory l;
        Pair memory m;
        uint256 k;
        ((l, m), k) = (swapped(x, y), 1);
        m.a = 77;
        l.b = 88;
        return (x.a, y.b, k);
    }

    function conditional(Pair memory x, Pair memory y) external pure returns (uint256, uint256, uint256, uint256) {
        Pair memory l;
        Pair memory m;
        uint256 k;
        ((l, m), k) = x.a > 100 ? ((x, y), 1) : ((y, x), 2);
        m.a = 77;
        l.b = 88;
        return (x.a, x.b, y.a, y.b);
    }

    function innerConditional(Pair memory x, Pair memory y) external pure returns (uint256, uint256, uint256, uint256) {
        Pair memory l;
        Pair memory m;
        uint256 k;
        ((l, m), k) = (x.a > 100 ? (x, y) : (y, x), 3);
        m.a = 77;
        l.b = 88;
        return (x.a, x.b, y.a, y.b);
    }

    function flatConditional(Pair memory x, Pair memory y) external pure returns (uint256, uint256, uint256, uint256) {
        Pair memory l;
        Pair memory m;
        (l, m) = x.a > 100 ? (x, y) : (y, x);
        m.a = 77;
        l.b = 88;
        return (x.a, x.b, y.a, y.b);
    }

    function flatCall(Pair memory x, Pair memory y) external pure returns (uint256, uint256, uint256, uint256) {
        Pair memory l;
        Pair memory m;
        (l, m) = swapped(x, y);
        m.a = 77;
        l.b = 88;
        return (x.a, x.b, y.a, y.b);
    }

    function components(Pair memory x, Pair memory y) external pure returns (uint256, uint256, uint256, uint256) {
        Pair memory l;
        Pair memory m;
        uint256 k;
        (l, m, k) = (same(x), x.a > 100 ? x : y, 1);
        l.a = 77;
        m.b = 88;
        return (x.a, x.b, y.a, y.b);
    }

    function element(Pair memory x, Pair memory y) external pure returns (uint256, uint256, uint256) {
        Pair[2] memory held;
        Pair memory m;
        uint256 k;
        ((held[0], m), k) = ((y, x), 1);
        m.a = 77;
        held[0].b = 88;
        return (x.a, y.b, k);
    }

    /// The returned object is the one the modifier writes after the body.
    function late(Pair memory x, Pair memory y) external bump(x) returns (Pair memory) {
        Pair memory l;
        Pair memory m;
        uint256 k;
        ((l, m), k) = ((y, x), 1);
        return m;
    }

    function stored() external returns (uint256, uint256, uint256) {
        uint256[] storage p = one;
        uint256[] storage q = one;
        uint256 k;
        ((p, q), k) = ((two, one), 1);
        p.push(7);
        q.push(8);
        q.push(9);
        return (two.length, one.length, k);
    }
}
