// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

/// A contract created with `new` is funded for what it can be shown to need and an allowance for what it does after
/// its construction (Costs the escrow pays).
contract Leaf {
    uint256 public value;

    constructor(uint256 v) {
        value = v;
    }
}

/// Creates a Leaf in a later call, not in its constructor.
contract Middle {
    Leaf public leaf;

    function make(uint256 v) external returns (uint256) {
        leaf = new Leaf(v);
        return leaf.value() + 1;
    }
}

/// Creates Leaves in a loop, which no count covers.
contract Looper {
    function many(uint256 n) external returns (uint256 made) {
        for (uint256 i = 0; i < n; ++i) {
            new Leaf(i);
            ++made;
        }
    }
}

contract Top {
    function run(uint256 v) external returns (uint256) {
        Middle middle = new Middle();
        return middle.make(v);
    }

    function middleBalance() external returns (uint256) {
        return address(new Middle()).balance;
    }

    function loops(uint256 n) external returns (uint256) {
        return new Looper().many(n);
    }
}
