// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

/// Under --child-programs-via-box the parent reads its child's program from its box; the child, which the parent
/// creates, embeds the program of its own child.
contract NestedGrandchild {
    uint256 public value;

    constructor(uint256 v) {
        value = v;
    }

    function triple() external view returns (uint256) {
        return value * 3;
    }
}

contract NestedChild {
    function make(uint256 v) external returns (uint256) {
        NestedGrandchild grandchild = new NestedGrandchild(v);
        return grandchild.triple() + 1;
    }
}

contract NestedParent {
    function run(uint256 v) external returns (uint256) {
        NestedChild child = new NestedChild();
        return child.make(v);
    }
}
