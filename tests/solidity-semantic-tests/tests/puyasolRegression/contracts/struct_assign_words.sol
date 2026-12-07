// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

/// Raw storage words around whole-struct assignments into a packed struct:
/// does the padding (bytes no member owns) survive the assignment?
contract StructAssignWords {
    struct Packed {
        uint64 y;
        uint64 z;
    }

    struct Mixed {
        uint8 a;
        uint256 b;
        uint16 c;
    } // three words; words 0 and 2 are partial

    Packed packed;
    Packed other;
    Mixed mixed;
    Packed[] arr;
    Packed[] src;

    function setWord(uint256 slot, uint256 v) external {
        assembly { sstore(slot, v) }
    }

    function word(uint256 slot) external view returns (uint256 v) {
        assembly { v := sload(slot) }
    }

    function slots() external pure returns (uint256 p, uint256 o, uint256 m, uint256 a) {
        assembly {
            p := packed.slot
            o := other.slot
            m := mixed.slot
            a := arr.slot
        }
    }

    function arrData() external pure returns (uint256) {
        uint256 s;
        assembly { s := arr.slot }
        return uint256(keccak256(abi.encode(s)));
    }

    function seedOther() external {
        other = Packed(0x55, 0x66);
        src.push(Packed(11, 12));
        src.push(Packed(13, 14));
    }

    function assignLiteral() external {
        packed = Packed(5, 6);
    }

    function assignMemory() external {
        Packed memory m = Packed(7, 8);
        packed = m;
    }

    function assignStorage() external {
        packed = other;
    }

    function assignMembers() external {
        packed.y = 1;
        packed.z = 2;
    }

    function assignMixed() external {
        mixed = Mixed(1, 2, 3);
    }

    function assignMixedMemory() external {
        Mixed memory m = Mixed(4, 5, 6);
        mixed = m;
    }

    function pushElement() external {
        arr.push(Packed(1, 2));
    }

    function assignArray() external {
        arr = src;
    }

    function setElement(uint256 i) external {
        arr[i] = Packed(21, 22);
    }

    function values() external view returns (uint64, uint64, uint8, uint256, uint16) {
        return (packed.y, packed.z, mixed.a, mixed.b, mixed.c);
    }
}
