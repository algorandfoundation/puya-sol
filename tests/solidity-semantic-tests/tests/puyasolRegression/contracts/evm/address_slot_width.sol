// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

/// An address alone in its storage slot is a 160-bit field: a read takes the low 160 bits of the word and a write
/// keeps the other 96.
contract AddressSlotWidth {
    address owner;
    address[] list;
    address[2] pair;
    mapping(uint256 => address) byId;

    function slotOf(uint256 which) internal pure returns (uint256 slot) {
        assembly {
            switch which
            case 0 { slot := owner.slot }
            case 1 {
                mstore(0, list.slot)
                slot := keccak256(0, 32)
            }
            case 2 { slot := add(pair.slot, 1) }
            default {
                mstore(0, 7)
                mstore(32, byId.slot)
                slot := keccak256(0, 64)
            }
        }
    }

    function fill(uint256 which) internal {
        if (which == 1 && list.length == 0) list.push();
        uint256 slot = slotOf(which);
        assembly { sstore(slot, not(0)) }
    }

    function value(uint256 which) internal view returns (address) {
        return which == 0 ? owner : which == 1 ? list[0] : which == 2 ? pair[1] : byId[7];
    }

    function readAfterFullWord(uint256 which) external returns (address read, bool isLow160) {
        fill(which);
        read = value(which);
        isLow160 = read == address(type(uint160).max);
    }

    function writeAfterFullWord(uint256 which) external returns (bytes32 word) {
        fill(which);
        address a = address(0x1234);
        if (which == 0) owner = a;
        else if (which == 1) list[0] = a;
        else if (which == 2) pair[1] = a;
        else byId[7] = a;
        uint256 slot = slotOf(which);
        assembly { word := sload(slot) }
    }

    function copiesAfterFullWord() external returns (address fromList, address fromPair) {
        fill(1);
        fill(2);
        address[] memory copied = list;
        address[2] memory copiedPair = pair;
        return (copied[0], copiedPair[1]);
    }
}
