// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

/// Writes whose path does not start at a variable: the object written is reached through a conditional, a cast,
/// an inline array or an assignment somewhere down the path.
contract WriteThroughUnnamedReference {
    struct Pair {
        uint256 a;
        uint256 b;
    }

    struct Holder {
        Pair p;
        uint256[] list;
    }

    struct Named {
        string name;
        uint256 k;
    }

    function direct(Pair memory x, Pair memory y) external pure returns (uint256, uint256) {
        (x.a > 100 ? y : x).a = 77;
        return (x.a, y.a);
    }

    function member(Holder memory h, Holder memory k) external pure returns (uint256, uint256) {
        (h.p.a > 100 ? k : h).p.a = 77;
        return (h.p.a, k.p.a);
    }

    function element(Holder memory h, Holder memory k) external pure returns (uint256, uint256) {
        (h.p.a > 100 ? k : h).list[0] = 77;
        return (h.list[0], k.list[0]);
    }

    function arrayElement(Pair[] memory xs, Pair[] memory ys) external pure returns (uint256, uint256) {
        (xs[0].a > 100 ? ys : xs)[0].a = 77;
        return (xs[0].a, ys[0].a);
    }

    function nestedConditional(Pair memory x, Pair memory y, Pair memory z) external pure returns (uint256, uint256, uint256) {
        (x.a > 100 ? (x.b > 100 ? z : y) : x).a = 77;
        return (x.a, y.a, z.a);
    }

    function castMember(Named memory n) external pure returns (string memory) {
        bytes(n.name)[0] = 0x77;
        return n.name;
    }

    function castOfConditional(string memory s, string memory t) external pure returns (string memory, string memory) {
        bytes(bytes(s).length > 2 ? t : s)[0] = 0x77;
        return (s, t);
    }

    function conditionalOfMembers(Holder memory h, Holder memory k) external pure returns (uint256, uint256) {
        (h.p.a > 100 ? k.p : h.p).a = 77;
        return (h.p.a, k.p.a);
    }

    function increment(Holder memory h, Holder memory k) external pure returns (uint256, uint256) {
        (h.p.a > 100 ? k : h).p.b++;
        return (h.p.b, k.p.b);
    }

    function deleteMember(Holder memory h, Holder memory k) external pure returns (uint256, uint256) {
        delete (h.p.a > 100 ? k : h).p.b;
        return (h.p.b, k.p.b);
    }

    function inlineArray(Pair memory x, Pair memory y) external pure returns (uint256, uint256) {
        [y, x][1].a = 77;
        return (x.a, y.a);
    }

    function assignmentBase(Holder memory h, Holder memory k) external pure returns (uint256, uint256) {
        Holder memory g;
        (g = h.p.a > 100 ? k : h).p.a = 77;
        return (h.p.a, k.p.a);
    }
}
