// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;
// CUSTOM regression fixture (NOT vendored).
//
// OZ Checkpoints._unsafeAccess writes through a storage reference whose slot is
// computed by ARITHMETIC in assembly:
//     assembly { mstore(0, self.slot); r.slot := add(keccak256(0, 0x20), pos) }
// The named layout lowered that lvalue to a constant (a dropped store) and had to
// refuse it; slot storage derives the element slot exactly as the EVM does.
library Ckpt {
    struct Item { uint224 value; }

    function unsafeAccess(Item[] storage self, uint256 pos)
        internal pure returns (Item storage r)
    {
        assembly {
            mstore(0, self.slot)
            r.slot := add(keccak256(0, 0x20), pos)
        }
    }
}

contract AssignTargetConstant {
    Ckpt.Item[] private items;

    function push(uint224 v) external { items.push(Ckpt.Item(v)); }

    function overwriteLast(uint224 v) external {
        Ckpt.unsafeAccess(items, items.length - 1).value = v;
    }

    function at(uint256 pos) external view returns (uint224) { return Ckpt.unsafeAccess(items, pos).value; }
    function length() external view returns (uint256) { return items.length; }
}
