pragma solidity ^0.8.28;

// Packed address fields under raw sstore/sload (EVM profile: no algorand-address form).
contract PackedAddressChecks {
    address value;
    uint96 neighbor;
    struct Reverse { uint96 neighbor; address value; }
    mapping(uint256 => Reverse) entries;
    function clearRaw() external returns (bool) {
        value = msg.sender;
        assembly { sstore(value.slot, 0) }
        return value == address(0);
    }
    function keepNeighbor() external returns (bool) {
        value = msg.sender; neighbor = 3;
        assembly { sstore(value.slot, or(and(sload(value.slot), sub(shl(160, 1), 1)), shl(160, 17))) }
        return value == msg.sender && neighbor == 17;
    }
    function changeRestore() external returns (bool) {
        value = msg.sender;
        uint256 old;
        assembly { old := sload(value.slot) sstore(value.slot, 0) sstore(value.slot, old) }
        return value == address(uint160(old));
    }
    function mapped(bool clear, bool typed) external returns (bool) {
        Reverse storage entry = entries[17];
        entry.neighbor = 3; entry.value = msg.sender;
        if (typed) delete entries[17];
        else if (clear) { assembly { sstore(entry.slot, 0) } }
        else { assembly { sstore(entry.slot, or(and(sload(entry.slot), not(sub(shl(96, 1), 1))), 17)) } }
        return (clear || typed) ? entry.value == address(0) : entry.value == msg.sender && entry.neighbor == 17;
    }
}
