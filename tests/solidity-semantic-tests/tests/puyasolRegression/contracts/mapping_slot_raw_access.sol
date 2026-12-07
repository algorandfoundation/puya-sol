// SPDX-License-Identifier: MIT
pragma solidity ^0.8.24;

// Raw storage access derived from a mapping's .slot: the EVM entry slot is
// keccak256(key . slot).
contract MappingSlotRaw {
    mapping(uint256 => uint256) m;

    function set(uint256 k, uint256 v) external { m[k] = v; }
    function get(uint256 k) external view returns (uint256) { return m[k]; }

    function rawGet(uint256 k) external view returns (uint256 v) {
        assembly { mstore(0, k) mstore(0x20, m.slot) v := sload(keccak256(0, 0x40)) }
    }

    function rawSet(uint256 k, uint256 v) external {
        assembly { mstore(0, k) mstore(0x20, m.slot) sstore(keccak256(0, 0x40), v) }
    }

    function pointerGet(uint256 k) external view returns (uint256 v) {
        mapping(uint256 => uint256) storage p = m;
        assembly { mstore(0, k) mstore(0x20, p.slot) v := sload(keccak256(0, 0x40)) }
    }
}
