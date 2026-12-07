// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

/// Assembly that reads a slot solc derives with keccak256, written as a number: element 0 of `arr` lives at
/// keccak256(0), `m[0]` at keccak256(0 . 1). Under --storage-hash sha256 the typed writes go elsewhere, so the
/// program is refused there.
contract YulStorageLiteralSlots {
    uint256[] arr;
    mapping(uint256 => uint256) m;

    function push() external {
        arr.push(5);
        m[0] = 6;
    }
    function readElement() external view returns (uint256 r) {
        assembly { r := sload(0x290decd9548b62a8d60345a988386fc84ba6bc95484008f6362f93160ef3e563) }
    }
    function readMapping() external view returns (uint256 r) {
        assembly { r := sload(0xa6eef7e35abe7026729641147f7915573c7e97b47efa546f5f6e3230263bcb49) }
    }
}
