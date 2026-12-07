// SPDX-License-Identifier: MIT
pragma solidity ^0.8.29;

// Few slots, but at absolute slots 100 and 101: past the first 64-slot page.
contract LayoutAtHighBase layout at 100 {
    uint256 x;
    uint64 y;

    function set(uint256 v) public returns (uint256, uint256) {
        x = v;
        y = uint64(v + 1);
        return (x, y);
    }

    function get() public view returns (uint256, uint256) {
        return (x, y);
    }
}

// Straddles the page boundary: slots 42 to 71 while spanning 30 slots.
contract LayoutAtStraddle layout at 42 {
    uint256[29] pad;
    uint256 last;

    function set(uint256 v) public returns (uint256) {
        last = v;
        pad[28] = v + 1;
        return last + pad[28];
    }

    function get() public view returns (uint256, uint256) {
        return (last, pad[28]);
    }
}
