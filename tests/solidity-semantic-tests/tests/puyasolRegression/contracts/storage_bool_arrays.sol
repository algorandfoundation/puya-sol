// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

// Storage bool[] in every shape that reaches a box-backed bit-packed bool
// array: direct, struct member, mapping value and nested. Consecutive trues
// and a byte-boundary crossing tell byte packing from bit packing.
contract StorageBoolArrays {
    struct Holder {
        uint8 tag;
        bool[] flags;
    }

    bool[] flags;
    Holder holder;
    mapping(uint256 => bool[]) byKey;
    bool[][] nested;

    function pushDirect(bool[] calldata values) external returns (uint256 mask, uint256 len) {
        for (uint256 i = 0; i < values.length; i++) flags.push(values[i]);
        len = flags.length;
        for (uint256 i = 0; i < len; i++) if (flags[i]) mask |= 1 << i;
    }

    function popDirect() external returns (uint256 mask, uint256 len) {
        flags.pop();
        len = flags.length;
        for (uint256 i = 0; i < len; i++) if (flags[i]) mask |= 1 << i;
    }

    function setDirect(uint256 index, bool value) external returns (uint256 mask) {
        flags[index] = value;
        for (uint256 i = 0; i < flags.length; i++) if (flags[i]) mask |= 1 << i;
    }

    function readDirect(uint256 index) external view returns (bool) {
        return flags[index];
    }

    function copyDirect() external view returns (bool[] memory) {
        return flags;
    }

    function pushMember(bool[] calldata values) external returns (uint256 mask, uint256 len, uint8 tag) {
        holder.tag = 7;
        for (uint256 i = 0; i < values.length; i++) holder.flags.push(values[i]);
        len = holder.flags.length;
        for (uint256 i = 0; i < len; i++) if (holder.flags[i]) mask |= 1 << i;
        tag = holder.tag;
    }

    function popMember() external returns (uint256 mask, uint256 len) {
        holder.flags.pop();
        len = holder.flags.length;
        for (uint256 i = 0; i < len; i++) if (holder.flags[i]) mask |= 1 << i;
    }

    function readMember(uint256 index) external view returns (bool) {
        return holder.flags[index];
    }

    function copyMember() external view returns (bool[] memory, uint8) {
        Holder memory copy = holder;
        return (copy.flags, copy.tag);
    }

    function pushKeyed(uint256 key, bool[] calldata values) external returns (uint256 mask, uint256 len) {
        for (uint256 i = 0; i < values.length; i++) byKey[key].push(values[i]);
        len = byKey[key].length;
        for (uint256 i = 0; i < len; i++) if (byKey[key][i]) mask |= 1 << i;
    }

    function popKeyed(uint256 key) external returns (uint256 mask, uint256 len) {
        byKey[key].pop();
        len = byKey[key].length;
        for (uint256 i = 0; i < len; i++) if (byKey[key][i]) mask |= 1 << i;
    }

    function readKeyed(uint256 key, uint256 index) external view returns (bool) {
        return byKey[key][index];
    }

    function pushNested(bool[] calldata values) external returns (uint256 mask, uint256 len, uint256 outer) {
        if (nested.length == 0) nested.push();
        for (uint256 i = 0; i < values.length; i++) nested[0].push(values[i]);
        len = nested[0].length;
        for (uint256 i = 0; i < len; i++) if (nested[0][i]) mask |= 1 << i;
        outer = nested.length;
    }

    function readNested(uint256 index) external view returns (bool) {
        return nested[0][index];
    }
}
