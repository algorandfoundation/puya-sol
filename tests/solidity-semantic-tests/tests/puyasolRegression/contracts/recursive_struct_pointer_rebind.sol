// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// A storage pointer of a recursive struct type is set, nothing is copied: solc's overlap check (0.8.39) is for a
// value stored to a storage place. `Keyed` holds a mapping, which a pointer's type may hold and the type of a
// stored value may not.
contract PointerRebind {
    struct Keyed { uint256 v; mapping(uint256 => uint256) m; Keyed[] children; }
    struct Node { uint256 v; Node[] children; }
    Keyed keyed;
    Node root;

    function rebindKeyed() external returns (uint256, uint256, uint256) {
        Keyed storage p = keyed;
        keyed.children.push();
        p.v = 1;
        p = keyed.children[0];
        p.v = 3;
        p.m[7] = 9;
        return (keyed.v, keyed.children[0].v, keyed.children[0].m[7]);
    }

    function rebindKeyedInTuple() external returns (uint256, uint256, uint256) {
        Keyed storage p = keyed;
        keyed.children.push();
        uint256 n;
        (p, n) = (keyed.children[0], 5);
        p.v = n;
        return (keyed.v, keyed.children[0].v, keyed.children.length);
    }

    function rebindInTuple() external returns (uint256, uint256, uint256) {
        Node storage p = root;
        root.children.push();
        Node storage q = root.children[0];
        (p, q) = (q, p);
        p.v = 3;
        q.v = 4;
        return (root.v, root.children[0].v, root.children.length);
    }
}
