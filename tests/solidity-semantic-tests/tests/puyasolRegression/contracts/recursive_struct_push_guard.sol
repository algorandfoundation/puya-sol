// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// A pushed value that the new element holds. An array's element past its length holds nothing unless assembly
// stored there, so only such a store makes the case. solc 0.8.39's legacy pipeline stores a pushed value of a
// recursive struct type as it stores an assigned one, through its overlap check, and the new element gets the
// value as it was; its via-IR pipeline copies in place, and the copy of the value's own children clears them.
contract PushGuard {
    struct Node { Node[] children; uint256 v; }
    Node root;

    // The element the push appends has a child array of one node, stored by assembly; that node is pushed.
    function pushChildOfNewElement() external returns (uint256 count, uint256 v, uint256 childCount, uint256 childV) {
        Node[] storage array = root.children;
        bytes32 element;
        assembly { mstore(0, array.slot) element := keccak256(0, 0x20) sstore(element, 1) }
        Node storage inner;
        assembly { mstore(0, element) inner.slot := keccak256(0, 0x20) }
        inner.v = 7;
        inner.children.push();
        inner.children[0].v = 9;
        array.push(inner);
        count = array.length;
        v = array[0].v;
        childCount = array[0].children.length;
        if (childCount != 0) childV = array[0].children[0].v;
    }

    // The pushed value starts one word into the new element: both pipelines give the same.
    function pushInsideNewElement() external returns (uint256 count, uint256 v, uint256 childCount) {
        Node[] storage array = root.children;
        Node storage inside;
        assembly { mstore(0, array.slot) inside.slot := add(keccak256(0, 0x20), 1) }
        inside.v = 5;
        array.push(inside);
        count = array.length;
        v = array[0].v;
        childCount = array[0].children.length;
    }
}
