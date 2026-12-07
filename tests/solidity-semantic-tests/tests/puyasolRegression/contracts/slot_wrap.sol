// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// A struct pointer one slot past type(uint256).max: EVM wraps its `.slot` (and
// every access through it) mod 2^256, so the field lives in slot 0.
contract SlotWrap {
    struct In { uint256 v; }
    struct Out { uint256 pad; In inner; }
    uint256 public zero; // slot 0

    function at(uint256 s) internal pure returns (Out storage o) { assembly { o.slot := s } }

    function innerSlot() external view returns (uint256 r) {
        In storage i = at(type(uint256).max).inner;
        assembly { r := i.slot }
    }

    function innerSlotIsZero() external view returns (bool z) {
        In storage i = at(type(uint256).max).inner;
        assembly { z := eq(i.slot, 0) }
    }

    function writeWrapped(uint256 x) external returns (uint256 viaAsm, uint256 viaGetter) {
        at(type(uint256).max).inner.v = x;
        assembly { viaAsm := sload(0) }
        viaGetter = zero;
    }
}
