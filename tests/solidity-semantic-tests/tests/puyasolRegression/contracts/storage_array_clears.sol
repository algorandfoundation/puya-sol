// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// `delete` of storage arrays whose elements share words (uint64) or are structs with packed members: every word
// the elements held reads zero afterwards, except, in solc's legacy pipeline, the bytes of a packed word that no
// member owns. The guards around the arrays must not change.
contract StorageArrayClears {
    struct Entry { uint256 id; uint128 lo; uint64 x; uint64 y; bool flag; }
    struct Full { uint128 a; uint128 b; uint256 c; }

    uint256 public before = type(uint256).max;
    uint64[] public quads;
    Entry[] public entries;
    Entry[3] public fixedEntries;
    Full[] public fulls;
    uint256 public afterwards = type(uint256).max;

    function fill(uint256 n) external {
        for (uint256 i; i < n; ++i) {
            quads.push(uint64(i + 1));
            entries.push(Entry(i + 1, uint128(i + 2), uint64(i + 3), uint64(i + 4), i % 2 == 0));
            fulls.push(Full(uint128(i + 5), uint128(i + 6), i + 7));
            fixedEntries[i % 3] = Entry(i + 8, uint128(i + 9), uint64(i + 10), uint64(i + 11), true);
        }
    }

    function base(uint256 which) internal pure returns (uint256 slot) {
        if (which == 0) { assembly { slot := quads.slot } }
        else if (which == 1) { assembly { slot := entries.slot } }
        else if (which == 2) { assembly { slot := fulls.slot } }
        else { assembly { slot := fixedEntries.slot } return slot; }
        return uint256(keccak256(abi.encode(slot)));
    }

    /// Sets bytes no member owns in the last word of entry `i` of `entries` (`which` 1) or `fixedEntries` (3).
    function dirty(uint256 which, uint256 i, uint256 high) external {
        uint256 slot = base(which) + 3 * i + 2;
        assembly { sstore(slot, or(sload(slot), shl(8, high))) }
    }

    function clearQuads() external { delete quads; }
    function clearEntries() external { delete entries; }
    function clearFixed() external { delete fixedEntries; }
    function clearFulls() external { delete fulls; }

    function lengths() external view returns (uint256, uint256, uint256) {
        return (quads.length, entries.length, fulls.length);
    }

    /// The word `i` places after the first data word of array `which`.
    function raw(uint256 which, uint256 i) external view returns (uint256 word) {
        uint256 slot = base(which) + i;
        assembly { word := sload(slot) }
    }

    function guards() external view returns (uint256) { return before & afterwards; }
}
