// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// A copy from storage onto its own slot changes nothing: solc compares the two slots when the copy runs and skips
// it. A copy between two slots builds every word it writes from zero. Each `run` stores a word whose bytes outside
// the elements are not zero, makes one copy and answers the word read back with sload: the same word when the
// copy was onto itself, the elements alone when it was not.
abstract contract Words {
    // Two elements of uint8 (7 and 8), 0xaa in the byte after them and 0x55 in the top byte.
    uint256 constant WORD = 0x5500000000000000000000000000000000000000000000000000000000aa0807;

    function set(uint256 slot) internal {
        assembly { sstore(slot, WORD) }
    }

    function word(uint256 slot) internal view returns (uint256 w) {
        assembly { w := sload(slot) }
    }

    function data(uint256 slot) internal pure returns (uint256 d) {
        assembly {
            mstore(0, slot)
            d := keccak256(0, 32)
        }
    }
}

contract Direct is Words {
    uint8[2] a;

    function run() external returns (uint256) {
        uint256 slot;
        assembly { slot := a.slot }
        set(slot);
        a = a;
        return word(slot);
    }
}

contract ThroughPointer is Words {
    uint8[2] a;

    function run() external returns (uint256) {
        uint256 slot;
        assembly { slot := a.slot }
        set(slot);
        uint8[2] storage p = a;
        a = p;
        return word(slot);
    }
}

contract ThroughFunction is Words {
    uint8[2] a;

    function same() internal view returns (uint8[2] storage) {
        return a;
    }

    function run() external returns (uint256) {
        uint256 slot;
        assembly { slot := a.slot }
        set(slot);
        a = same();
        return word(slot);
    }
}

// The source is chosen when the call runs: itself (1) or the other array (0).
contract Conditional is Words {
    uint8[2] a;
    uint8[2] b;

    function run(uint256 self) external returns (uint256) {
        uint256 slot;
        assembly { slot := a.slot }
        set(slot);
        b[0] = 3;
        a = self == 1 ? a : b;
        return word(slot);
    }
}

contract Tuple is Words {
    uint8[2] a;
    uint256 n;

    function run() external returns (uint256) {
        uint256 slot;
        assembly { slot := a.slot }
        set(slot);
        (a, n) = (a, 1);
        return word(slot);
    }
}

contract StructWhole is Words {
    struct Holder { uint8[2] a; uint256 n; }
    Holder h;

    function run() external returns (uint256) {
        uint256 slot;
        assembly { slot := h.slot }
        set(slot);
        h = h;
        return word(slot);
    }
}

contract StructMember is Words {
    struct Holder { uint256 n; uint8[2] a; }
    Holder h;

    function run() external returns (uint256) {
        uint256 slot;
        assembly { slot := add(h.slot, 1) }
        set(slot);
        h.a = h.a;
        return word(slot);
    }
}

contract Dynamic is Words {
    uint8[] a;

    function run() external returns (uint256) {
        uint256 slot;
        assembly { slot := a.slot }
        a.push(7);
        a.push(8);
        set(data(slot));
        a = a;
        return word(data(slot));
    }
}

// The two keys are equal (1) or not (0) when the call runs.
contract MappingElement is Words {
    mapping(uint256 => uint8[2]) m;

    function run(uint256 self) external returns (uint256) {
        uint8[2] storage target = m[5];
        uint256 slot;
        assembly { slot := target.slot }
        set(slot);
        m[4][0] = 3;
        m[5] = m[4 + self];
        return word(slot);
    }
}

// The two indexes are equal (1) or not (0) when the call runs.
contract NestedElement is Words {
    uint8[2][3] rows;

    function run(uint256 self) external returns (uint256) {
        uint256 slot;
        assembly { slot := add(rows.slot, 2) }
        set(slot);
        rows[1][0] = 3;
        rows[2] = rows[1 + self];
        return word(slot);
    }
}

// One element a word, which it does not fill.
contract Wide is Words {
    uint136[2] a;

    function run() external returns (uint256) {
        uint256 slot;
        assembly { slot := a.slot }
        set(slot);
        a = a;
        return word(slot);
    }
}

// A pointer of a shorter array type set to the destination's slot: the copy would clear the two elements past
// the source's length, and is skipped.
contract ShorterTypeSameSlot is Words {
    uint8[4] a;

    function run() external returns (uint256) {
        uint256 slot;
        assembly { slot := a.slot }
        uint8[2] storage p;
        assembly { p.slot := slot }
        set(slot);
        a = p;
        return word(slot);
    }
}

contract StructArray is Words {
    struct Pair { uint8 x; uint16 y; }
    Pair[2] pairs;

    function run() external returns (uint256) {
        uint256 slot;
        assembly { slot := pairs.slot }
        set(slot);
        pairs = pairs;
        return word(slot);
    }
}

contract Bytes is Words {
    bytes a;

    function run() external returns (uint256) {
        uint256 slot;
        assembly { slot := a.slot }
        // A short value of three bytes with 0xaa after them.
        assembly { sstore(slot, 0x313233aa00000000000000000000000000000000000000000000000000000006) }
        a = a;
        return word(slot);
    }
}
