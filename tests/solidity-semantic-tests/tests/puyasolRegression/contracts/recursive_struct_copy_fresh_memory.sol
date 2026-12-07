// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// Memory allocated after a storage copy that solc 0.8.39 makes through memory (a recursive struct stored over a
// place that holds it). The source's copy stays above the free memory pointer, which is put back, so the next
// allocation takes the same bytes and has to zero them. The arrays are read in assembly: they are in memory.
abstract contract Fresh {
    function sum(uint256[] memory values) internal pure returns (uint256 total) {
        assembly {
            let count := mload(values)
            for { let i := 0 } lt(i, count) { i := add(i, 1) } {
                total := add(total, mload(add(add(values, 0x20), mul(i, 0x20))))
            }
        }
    }
}

contract FreshMemory is Fresh {
    struct Node { Node[] children; uint256 v; }
    Node root;
    uint256 marker;

    function grow() internal {
        delete root;
        root.v = 1;
        root.children.push();
        root.children[0].v = 2;
        root.children[0].children.push();
        root.children[0].children[0].v = 3;
    }

    function afterAssignment() external returns (uint256 v, uint256 total) {
        grow();
        root = root.children[0];
        total = sum(new uint256[](8));
        v = root.v;
    }

    function afterArrayAssignment() external returns (uint256 count, uint256 total) {
        grow();
        root.children = root.children[0].children;
        total = sum(new uint256[](8));
        count = root.children.length;
    }

    function afterTupleAssignment() external returns (uint256 v, uint256 total) {
        grow();
        (marker, root) = (7, root.children[0]);
        total = sum(new uint256[](8));
        v = root.v;
    }

    // The pushed value is a child of the element the push appends (stored there by assembly): solc's legacy
    // pipeline copies it through memory, its via-IR pipeline in place.
    function afterPush() external returns (uint256 v, uint256 total) {
        delete root;
        Node[] storage array = root.children;
        bytes32 element;
        assembly { mstore(0, array.slot) element := keccak256(0, 0x20) sstore(element, 1) }
        Node storage inner;
        assembly { mstore(0, element) inner.slot := keccak256(0, 0x20) }
        inner.v = 7;
        inner.children.push();
        inner.children[0].v = 9;
        array.push(inner);
        total = sum(new uint256[](8));
        v = array[0].v;
    }
}

// The copy is a state variable's initializer; the constructor allocates after it.
contract FreshMemoryAtCreation is Fresh {
    struct Node { Node[] children; uint256 v; }
    Node root = grow();
    uint256 public total;

    constructor() {
        total = sum(new uint256[](8)) + 100;
    }

    function grow() internal returns (Node storage) {
        root.children.push();
        root.children[0].v = 5;
        return root.children[0];
    }

    function v() external view returns (uint256) {
        return root.v;
    }
}
