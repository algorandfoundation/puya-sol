// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

/// Storage accessed in assembly at a slot that a Yul local names. The local is assigned once, from a constant or
/// from an expression over constants, so the slot is a number known when the contract is compiled.
contract YulConstantSlotAlias {
    uint256 private constant OWNER_SLOT = 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffff74873927;
    bytes32 private constant TAGGED_SLOT = 0x360894a13ba1a3210667c828492db98dca3e2076cc3735a920a3ca505d382bbc;
    mapping(uint256 => uint256) public balances;

    function setOwner(uint256 value) external returns (uint256 stored) {
        assembly {
            let ownerSlot := OWNER_SLOT
            sstore(ownerSlot, value)
            stored := sload(ownerSlot)
        }
    }
    function owner() external view returns (uint256 value) {
        assembly {
            let ownerSlot := OWNER_SLOT
            value := sload(ownerSlot)
        }
    }
    function setNext(uint256 value) external returns (uint256 stored) {
        assembly {
            let ownerSlot := OWNER_SLOT
            let next := add(ownerSlot, 1)
            let again := next
            sstore(again, value)
            stored := sload(next)
        }
    }
    function next() external view returns (uint256 value) {
        assembly { value := sload(add(OWNER_SLOT, 1)) }
    }
    function setTagged(uint256 value) external returns (uint256 stored) {
        assembly {
            let slot := TAGGED_SLOT
            sstore(slot, value)
            stored := sload(slot)
        }
    }
    function tagged() external view returns (uint256 value) {
        assembly { value := sload(TAGGED_SLOT) }
    }
    function setLiteral(uint256 value) external returns (uint256 stored) {
        assembly {
            let slot := 77
            let alias_ := slot
            sstore(alias_, value)
            stored := sload(alias_)
        }
    }
    function literal() external view returns (uint256 value) {
        assembly { value := sload(77) }
    }
    function setBalance(uint256 who, uint256 value) external returns (uint256) {
        balances[who] = value;
        return balances[who];
    }
}
