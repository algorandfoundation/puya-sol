// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// Copies between two places in storage whose words overlap: the source is a pointer set in assembly `below` words
// below or `above` words above the destination. solc's copy functions read and write in a fixed order, so the
// source is read as the copy leaves it: a struct member by member, a value array a word at a time with the next
// word read before the one before it is written, an array's tail cleared before its first element, bytes data
// one word at a time with the slot word last. Each function writes the words it reads, makes one copy and answers
// the words the copy leaves.

abstract contract Words {
    // Slots 0 .. n - 1 hold 100 + i.
    function fill(uint256 n) internal {
        assembly { for { let i := 0 } lt(i, n) { i := add(i, 1) } { sstore(i, add(100, i)) } }
    }

    // Slots 0 .. n - 1 hold i + 1 in each of their 32 bytes.
    function fillBytes(uint256 n) internal {
        assembly {
            for { let i := 0 } lt(i, n) { i := add(i, 1) } {
                sstore(i, mul(add(i, 1), 0x0101010101010101010101010101010101010101010101010101010101010101))
            }
        }
    }

    function word(uint256 slot) internal view returns (uint256 w) {
        assembly { w := sload(slot) }
    }

    function dataOf(uint256 slot) internal pure returns (uint256 d) {
        assembly {
            mstore(0, slot)
            d := keccak256(0, 32)
        }
    }
}

contract StructCopy is Words {
    struct S { uint256 a; uint256 b; uint256 c; uint256 d; }
    uint256[4] before;
    S s;
    uint256[4] after_;
    uint256 n;

    function copy(uint256 below, uint256 above) external returns (uint256, uint256, uint256, uint256) {
        fill(12);
        S storage p;
        assembly { p.slot := sub(add(s.slot, above), below) }
        s = p;
        return (s.a, s.b, s.c, s.d);
    }

    function tuple(uint256 below, uint256 above) external returns (uint256, uint256, uint256, uint256) {
        fill(12);
        S storage p;
        assembly { p.slot := sub(add(s.slot, above), below) }
        (s, n) = (p, 1);
        return (s.a, s.b, s.c, s.d);
    }
}

contract PackedStructCopy is Words {
    // Three words: a|b, c, d|e|f.
    struct P { uint128 a; uint128 b; uint256 c; uint64 d; uint64 e; uint128 f; }
    uint256[3] before;
    P p;
    uint256[3] after_;

    function copy(uint256 below, uint256 above)
        external returns (uint256, uint256, uint256, uint256, uint256, uint256)
    {
        // Word i: four 64-bit lanes, each i + 1.
        assembly {
            for { let i := 0 } lt(i, 9) { i := add(i, 1) } {
                sstore(i, mul(add(i, 1), 0x0001000000000000000100000000000000010000000000000001))
            }
        }
        P storage q;
        assembly { q.slot := sub(add(p.slot, above), below) }
        p = q;
        return (p.a, p.b, p.c, p.d, p.e, p.f);
    }
}

contract NestedStructCopy is Words {
    struct Inner { uint256 p; uint256 q; }
    // Six words: x, inner.p, inner.q, arr[0], arr[1], y.
    struct N { uint256 x; Inner inner; uint256[2] arr; uint256 y; }
    uint256[6] before;
    N n;
    uint256[6] after_;

    function copy(uint256 below, uint256 above)
        external returns (uint256, uint256, uint256, uint256, uint256, uint256)
    {
        fill(18);
        N storage q;
        assembly { q.slot := sub(add(n.slot, above), below) }
        n = q;
        return (n.x, n.inner.p, n.inner.q, n.arr[0], n.arr[1], n.y);
    }
}

contract ArrayCopy is Words {
    uint256[4] before;
    uint256[4] arr;
    uint256[4] after_;

    function copy(uint256 below, uint256 above) external returns (uint256, uint256, uint256, uint256) {
        fill(12);
        uint256[4] storage q;
        assembly { q.slot := sub(add(arr.slot, above), below) }
        arr = q;
        return (arr[0], arr[1], arr[2], arr[3]);
    }

    // A shorter source: the destination's last two elements are cleared before the copy.
    function shorter(uint256 below, uint256 above) external returns (uint256, uint256, uint256, uint256) {
        fill(12);
        uint256[2] storage q;
        assembly { q.slot := sub(add(arr.slot, above), below) }
        arr = q;
        return (arr[0], arr[1], arr[2], arr[3]);
    }
}

contract PackedArrayCopy is Words {
    // Three words, the last half used.
    uint256[3] before;
    uint128[5] arr;
    uint256[3] after_;

    function copy(uint256 below, uint256 above) external returns (uint256, uint256, uint256) {
        fill(9);
        uint128[5] storage q;
        assembly { q.slot := sub(add(arr.slot, above), below) }
        arr = q;
        uint256 slot;
        assembly { slot := arr.slot }
        return (word(slot), word(slot + 1), word(slot + 2));
    }
}

contract NestedArrayCopy is Words {
    uint256[6] before;
    uint256[2][3] rows;
    uint256[6] after_;

    function copy(uint256 below, uint256 above)
        external returns (uint256, uint256, uint256, uint256, uint256, uint256)
    {
        fill(18);
        uint256[2][3] storage q;
        assembly { q.slot := sub(add(rows.slot, above), below) }
        rows = q;
        return (rows[0][0], rows[0][1], rows[1][0], rows[1][1], rows[2][0], rows[2][1]);
    }
}

contract DynamicArrayCopy is Words {
    uint256[] dyn;

    // dyn holds `old` elements 200 + i (words past them zero); the source is a uint256[2] around its data.
    function copy(uint256 old, uint256 below, uint256 above)
        external returns (uint256, uint256, uint256, uint256, uint256)
    {
        uint256 slot;
        assembly { slot := dyn.slot }
        uint256 data = dataOf(slot);
        assembly {
            sstore(slot, old)
            for { let i := 0 } lt(i, 4) { i := add(i, 1) } { sstore(add(data, i), mul(lt(i, old), add(200, i))) }
        }
        uint256[2] storage q;
        assembly { q.slot := sub(add(data, above), below) }
        dyn = q;
        return (dyn.length, word(data), word(data + 1), word(data + 2), word(data + 3));
    }
}

contract PackedDynamicCopy is Words {
    uint64[] small;

    // small holds 7 elements 0x11 * (i + 1); the source is a uint64[5] (or uint64[2]) at its data word `above`.
    function copy(uint256 count, uint256 above) external returns (uint256, uint256, uint256) {
        uint256 slot;
        assembly { slot := small.slot }
        uint256 data = dataOf(slot);
        assembly {
            sstore(slot, 7)
            sstore(data, 0x0000000000000044000000000000003300000000000000220000000000000011)
            sstore(add(data, 1), 0x0000000000000000000000000000007700000000000000660000000000000055)
        }
        if (count == 5) {
            uint64[5] storage q;
            assembly { q.slot := add(data, above) }
            small = q;
        } else {
            uint64[2] storage q2;
            assembly { q2.slot := add(data, above) }
            small = q2;
        }
        return (small.length, word(data), word(data + 1));
    }
}

contract ConvertingCopy is Words {
    uint256[3] before;
    uint16[40] wide; // three words, sixteen to a word
    uint256[3] after_;

    // The source is a uint8[40] (two words).
    function copy(uint256 below, uint256 above) external returns (uint256, uint256, uint256) {
        fillBytes(9);
        uint8[40] storage q;
        assembly { q.slot := sub(add(wide.slot, above), below) }
        wide = q;
        uint256 slot;
        assembly { slot := wide.slot }
        return (word(slot), word(slot + 1), word(slot + 2));
    }
}

contract WideningCopy is Words {
    uint256[3] before;
    uint64[40] wide; // ten words, four to a word
    uint256[3] after_;

    // A uint8[40] source word lasts 32 elements: it is read again when used up, after eight words were written.
    function copy(uint256 below, uint256 above) external returns (uint256, uint256, uint256, uint256) {
        fillBytes(16);
        uint8[40] storage q;
        assembly { q.slot := sub(add(wide.slot, above), below) }
        wide = q;
        return (wide[0], wide[31], wide[32], wide[39]);
    }
}

contract DynamicConvertingCopy is Words {
    uint16[] dst;

    // dst holds 20 elements 0x101 * (i + 1) in two words; the source, a uint8[17] at its second data word,
    // reads that word after the shrink kept only its first element.
    function copy(uint256 above) external returns (uint256, uint256, uint256, uint256) {
        uint256 slot;
        assembly { slot := dst.slot }
        uint256 data = dataOf(slot);
        assembly {
            sstore(slot, 20)
            sstore(data, 0x10100f0f0e0e0d0d0c0c0b0b0a0a090908080707060605050404030302020101)
            sstore(add(data, 1), 0x0000000000000000000000000000000000000000000000001414131312121111)
            sstore(add(data, 2), 0)
        }
        uint8[17] storage q;
        assembly { q.slot := add(data, above) }
        dst = q;
        return (dst.length, word(data), word(data + 1), word(data + 2));
    }
}

contract StructArrayCopy is Words {
    struct T { uint256 x; uint256 y; }
    uint256[6] before;
    T[3] fixedList;
    uint256[6] after_;
    T[] list;

    function copyFixed(uint256 below, uint256 above)
        external returns (uint256, uint256, uint256, uint256, uint256, uint256)
    {
        fill(18);
        T[3] storage q;
        assembly { q.slot := sub(add(fixedList.slot, above), below) }
        fixedList = q;
        return (fixedList[0].x, fixedList[0].y, fixedList[1].x, fixedList[1].y, fixedList[2].x, fixedList[2].y);
    }

    // list holds (10, 11), (12, 13), (14, 15); the source is a T[2] around its data.
    function copyDynamic(uint256 below, uint256 above)
        external returns (uint256, uint256, uint256, uint256, uint256, uint256)
    {
        uint256 slot;
        assembly { slot := list.slot }
        uint256 data = dataOf(slot);
        assembly {
            sstore(slot, 3)
            for { let i := 0 } lt(i, 6) { i := add(i, 1) } { sstore(add(data, i), add(10, i)) }
        }
        T[2] storage q;
        assembly { q.slot := sub(add(data, above), below) }
        list = q;
        return (list.length, word(data), word(data + 1), word(data + 2), word(data + 3), word(data + 4));
    }

    // list holds (1, 2), (3, 4): element 0 from the word below it.
    function element() external returns (uint256, uint256, uint256) {
        uint256 slot;
        assembly { slot := list.slot }
        uint256 data = dataOf(slot);
        assembly {
            sstore(slot, 2)
            for { let i := 0 } lt(i, 4) { i := add(i, 1) } { sstore(add(data, i), add(1, i)) }
        }
        T storage e0 = list[0];
        T storage e;
        assembly { e.slot := sub(e0.slot, 1) }
        list[0] = e;
        return (list[0].x, list[0].y, list[1].x);
    }

    // list holds (1, 2), (3, 4); the pushed element is the struct one word below the new element.
    function pushed(bool assigned) external returns (uint256, uint256, uint256) {
        uint256 slot;
        assembly { slot := list.slot }
        uint256 data = dataOf(slot);
        assembly {
            sstore(slot, 2)
            for { let i := 0 } lt(i, 6) { i := add(i, 1) } { sstore(add(data, i), mul(lt(i, 4), add(1, i))) }
        }
        T storage e;
        assembly { e.slot := add(data, 3) }
        if (assigned) list.push() = e;
        else list.push(e);
        return (list.length, list[2].x, list[2].y);
    }
}

contract BytesCopy is Words {
    bytes b;
    struct H { bytes b; }

    // b is long; the source's slot is b's first data word, a short value of three bytes: solc clears b's old data
    // words, that one among them, then reads the source again.
    function shortFromData() external returns (uint256) {
        b = "0123456789012345678901234567890123456789";
        uint256 slot;
        assembly { slot := b.slot }
        uint256 data = dataOf(slot);
        assembly { sstore(data, 0x6162630000000000000000000000000000000000000000000000000000000006) }
        bytes storage p;
        assembly { p.slot := data }
        b = p;
        return word(slot);
    }

    // The destination's slot is the source's second data word (a short value): solc writes it after the data
    // words, so the copy reads that word before it is overwritten.
    function headLast() external returns (uint256, uint256, uint256) {
        b = "0123456789012345678901234567890123456789012345678901234567890123456789"; // three data words
        uint256 slot;
        assembly { slot := b.slot }
        uint256 data = dataOf(slot);
        assembly { sstore(add(data, 1), 0x7879000000000000000000000000000000000000000000000000000000000004) }
        H storage h;
        assembly { h.slot := add(data, 1) }
        h.b = b;
        uint256 to = dataOf(data + 1);
        return (word(data + 1), word(to), word(to + 1));
    }

    // A short value whose slot holds bytes past its length: the copy keeps only its bytes.
    function dirtyShort() external returns (uint256) {
        assembly { sstore(7, 0x68696a6b00000000000000000000000000000000000000000000000000000004) }
        bytes storage p;
        assembly { p.slot := 7 }
        b = p;
        uint256 slot;
        assembly { slot := b.slot }
        return word(slot);
    }
}

// A state variable initialized from a struct one slot below it.
contract InitializerCopy {
    uint256 w0 = 10;
    uint256 w1 = 11;
    struct S { uint256 a; uint256 b; uint256 c; }
    S t = pick();

    function pick() internal pure returns (S storage p) {
        assembly { p.slot := 1 }
    }

    function get() external view returns (uint256, uint256, uint256) {
        return (t.a, t.b, t.c);
    }
}
