// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

/// A parenthesized write target, `(v.c) = x`, `(v.a)++`, `delete (v.c)`: SolcFacts::referenceSources skipped every
/// value-typed tuple component, parentheses included, so `(v.c)` had no memory root and the write lowered the target
/// as a read and stored into it (puya: "deserialization failed: 'SubroutineCallExpression'"; the full-compilation
/// bench's reflection-token family, CP's `(to_return.rDevelopment) = _getRValues2(..)`). Expectation: the same as
/// without the parentheses.
contract ParenthesizedTarget {
    struct V {
        uint256 a;
        uint256 b;
        uint256 c;
    }

    uint256 public stored;
    uint256[] public items;

    function scale(V memory s, uint256 r) internal pure returns (uint256) {
        return s.a * r;
    }

    function build(uint256 x) internal pure returns (V memory to_return) {
        to_return.a = x;
        (to_return.b) = x + 1;
        (to_return.c) = scale(to_return, 3);
        ((to_return.c)) += 0;
    }

    function memberTargets(uint256 x) external pure returns (uint256, uint256, uint256) {
        V memory v = build(x);
        return (v.a, v.b, v.c);
    }

    function unaryTargets(uint256 x) external pure returns (uint256, uint256, uint256) {
        V memory v;
        v.a = x;
        v.b = x;
        v.c = x;
        (v.a)++;
        ++(v.b);
        delete (v.c);
        ((v.a)) += 10;
        return (v.a, v.b, v.c);
    }

    function otherTargets(uint256 x) external returns (uint256, uint256, uint256) {
        uint256 local;
        (local) = x * 2;
        (stored) = x + 5;
        items.push(0);
        (items[0]) = x + 7;
        ((local)) += 1;
        (stored)++;
        delete ((items[0]));
        return (local, stored, items[0]);
    }
}
