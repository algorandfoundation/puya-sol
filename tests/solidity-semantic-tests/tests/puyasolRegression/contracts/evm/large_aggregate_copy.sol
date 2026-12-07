// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

// Copies of aggregates that may exceed 4 KB, as solc's: member by member, element by element. Storage to storage
// (one member over 4 KB, members over 4 KB only together, nested structs, dynamic arrays, bytes, mapping values,
// arrays of such structs), storage to memory and memory to storage, and push of such a value.
contract LargeStorageCopy {
    struct Big { uint256[150] v; uint64 tag; }
    struct Pair { uint256[80] x; uint256[80] y; }
    struct Nested { Big inner; uint8 k; }
    struct Dyn { uint256[] d; bytes b; uint16 small; }

    Big internal bigA;
    Big internal bigB;
    Pair internal pairA;
    Pair internal pairB;
    Nested internal nestA;
    Nested internal nestB;
    Big[2] internal twoA;
    Big[2] internal twoB;
    Dyn internal dynA;
    Dyn internal dynB;
    uint256[] internal wordsA;
    uint256[] internal wordsB;
    uint24[] internal packedA;
    uint24[] internal packedB;
    bytes internal bytesA;
    bytes internal bytesB;
    mapping(uint256 => Dyn) internal dynAt;
    Dyn[] internal listA;
    Dyn[] internal listB;
    Big[] internal pushed;

    function copyBig() external returns (uint256, uint256, uint256, uint64) {
        bigA.v[7] = 9;
        bigB.v[0] = 1;
        bigB.v[149] = 2;
        bigB.tag = 3;
        bigA = bigB;
        return (bigA.v[0], bigA.v[7], bigA.v[149], bigA.tag);
    }

    function copyPair() external returns (uint256, uint256, uint256) {
        pairA.y[79] = 6;
        pairB.x[79] = 4;
        pairB.y[0] = 5;
        pairA = pairB;
        return (pairA.x[79], pairA.y[0], pairA.y[79]);
    }

    function copyNested() external returns (uint256, uint64, uint8) {
        nestA.inner.tag = 9;
        nestB.inner.v[149] = 7;
        nestB.k = 8;
        nestA = nestB;
        return (nestA.inner.v[149], nestA.inner.tag, nestA.k);
    }

    function copyStaticOfStructs() external returns (uint256, uint256, uint64) {
        twoA[0].v[3] = 1;
        twoB[1].v[149] = 2;
        twoB[1].tag = 3;
        twoA = twoB;
        return (twoA[0].v[3], twoA[1].v[149], twoA[1].tag);
    }

    // 130 words (4,160 B) over 140.
    function copyWords() external returns (uint256, uint256, uint256) {
        for (uint256 i = 0; i < 140; i++) wordsA.push(i + 1000);
        for (uint256 i = 0; i < 130; i++) wordsB.push(i + 1);
        wordsA = wordsB;
        return (wordsA.length, wordsA[0], wordsA[129]);
    }

    function copyPacked() external returns (uint256, uint24, uint24, uint24) {
        for (uint24 i = 0; i < 40; i++) packedA.push(i + 500);
        for (uint24 i = 0; i < 25; i++) packedB.push(i + 1);
        packedA = packedB;
        return (packedA.length, packedA[0], packedA[9], packedA[24]);
    }

    function copyDyn() external returns (uint256, uint256, uint256, bytes1, uint16) {
        for (uint256 i = 0; i < 130; i++) dynB.d.push(i + 7);
        dynB.b = "a long-form bytes value, over thirty-one bytes";
        dynB.small = 5;
        dynA.d.push(1);
        dynA = dynB;
        return (dynA.d.length, dynA.d[129], dynA.b.length, dynA.b[2], dynA.small);
    }

    function copyMapping(uint256 key) external returns (uint256, uint256, bytes1, uint16) {
        dynAt[key].d.push(11);
        dynAt[key].d.push(12);
        dynAt[key].b = "xyz";
        dynAt[key].small = 13;
        dynAt[key + 1] = dynAt[key];
        dynA = dynAt[key + 1];
        return (dynA.d.length, dynA.d[1], dynA.b[2], dynA.small);
    }

    function copyList() external returns (uint256, uint256, uint256, bytes1) {
        listB.push();
        for (uint256 i = 0; i < 130; i++) listB[0].d.push(i);
        listB.push();
        listB[1].b = "q";
        listA.push();
        listA.push();
        listA.push();
        listA = listB;
        return (listA.length, listA[0].d.length, listA[0].d[129], listA[1].b[0]);
    }

    function copyBytes() external returns (uint256, bytes1, bytes1) {
        bytesB = new bytes(4100);
        bytesB[0] = 0x01;
        bytesB[4099] = 0x07;
        bytesA = "short";
        bytesA = bytesB;
        return (bytesA.length, bytesA[0], bytesA[4099]);
    }

    function copyBytesShort() external returns (uint256, bytes memory) {
        bytesA = new bytes(70);
        bytesB = "abc";
        bytesA = bytesB;
        return (bytesA.length, bytesA);
    }

    function pushBig() external returns (uint256, uint256, uint64) {
        bigB.v[149] = 41;
        bigB.tag = 42;
        pushed.push(bigB);
        return (pushed.length, pushed[0].v[149], pushed[0].tag);
    }
}

// The destination's old tail and dirty bits, read back through assembly (raw slots: one box per word here).
contract StorageCopyTails {
    struct S { uint256[] d; uint8 a; uint8 b; }

    uint256[] internal wordsA;
    uint256[] internal wordsB;
    uint24[] internal packedA;
    uint24[] internal packedB;
    bytes internal bytesA;
    bytes internal bytesB;
    S internal sA;
    S internal sB;

    function dataWord(uint256 slot, uint256 index) internal view returns (uint256 word) {
        assembly {
            mstore(0, slot)
            word := sload(add(keccak256(0, 32), index))
        }
    }

    function shrinkWords() external returns (uint256, uint256, uint256, uint256) {
        for (uint256 i = 0; i < 6; i++) wordsA.push(i + 10);
        for (uint256 i = 0; i < 3; i++) wordsB.push(i + 1);
        wordsA = wordsB;
        uint256 slot;
        assembly { slot := wordsA.slot }
        return (wordsA.length, dataWord(slot, 2), dataWord(slot, 3), dataWord(slot, 5));
    }

    // Twelve uint24s: words of ten (30 bytes) and two; dirty bytes above the lanes are not copied.
    function packedDirty() external returns (uint256, uint256, uint256, uint256) {
        for (uint24 i = 0; i < 25; i++) packedA.push(0xaaaaaa);
        for (uint24 i = 0; i < 12; i++) packedB.push(i + 1);
        uint256 slot;
        assembly { slot := packedB.slot }
        uint256 w0 = dataWord(slot, 0);
        uint256 w1 = dataWord(slot, 1);
        assembly {
            mstore(0, slot)
            let data := keccak256(0, 32)
            sstore(data, or(w0, shl(240, 0xffff)))
            sstore(add(data, 1), or(w1, shl(48, 0xbbbb)))
        }
        packedA = packedB;
        assembly { slot := packedA.slot }
        return (dataWord(slot, 0) >> 240, dataWord(slot, 1) >> 48, dataWord(slot, 2), packedA[11]);
    }

    function shrinkBytes() external returns (uint256, uint256, uint256, uint256) {
        bytesA = new bytes(70);
        bytesA[69] = 0x01;
        bytesB = new bytes(40);
        bytesB[39] = 0x02;
        bytesA = bytesB;
        uint256 slot;
        assembly { slot := bytesA.slot }
        uint256 header;
        assembly { header := sload(bytesA.slot) }
        uint256 kept = dataWord(slot, 1);
        uint256 dropped = dataWord(slot, 2);
        bytesB = "hi";
        bytesA = bytesB;
        assembly { header := add(header, sload(bytesA.slot)) }
        return (header, kept, dropped, dataWord(slot, 0) | dataWord(slot, 1));
    }

    function shrinkStruct() external returns (uint256, uint256, uint8, uint8) {
        for (uint256 i = 0; i < 4; i++) sA.d.push(i + 20);
        sB.d.push(5);
        sB.a = 6;
        sB.b = 7;
        sA = sB;
        uint256 slot;
        assembly { slot := sA.slot }
        return (sA.d.length, dataWord(slot, 1) + dataWord(slot, 3), sA.a, sA.b);
    }

    // Copying a struct onto itself through a pointer leaves it as it was, dirty padding included.
    function selfCopy() external returns (uint256, uint256) {
        sA.d.push(9);
        sA.a = 1;
        assembly { sstore(add(sA.slot, 1), or(sload(add(sA.slot, 1)), shl(200, 0xcc))) }
        S storage p = sA;
        sA = p;
        uint256 word;
        assembly { word := sload(add(sA.slot, 1)) }
        return (sA.d.length, word >> 200);
    }

    // solc's dirty bytes past a memory bytes' length: the last data word keeps only the value's bytes.
    function memoryDirtyTail() external returns (uint256, uint256) {
        bytes memory m = new bytes(40);
        m[39] = 0xff;
        assembly { mstore(m, 33) }
        bytesA = m;
        uint256 slot;
        assembly { slot := bytesA.slot }
        return (bytesA.length, dataWord(slot, 1));
    }
}

// Over 2**64 - 1 elements: solc panics 0x41 (an empty revert here). One box per word.
contract HugeStructCopy {
    struct H { uint256[2**64] v; uint256 k; }
    H internal h1;
    H internal h2;

    function copyHuge() external {
        h1 = h2;
    }
}

contract LargeMemoryCopy {
    struct Big { uint256[150] v; uint64 tag; }
    struct Dyn { uint256[] d; bytes b; uint16 small; }
    struct Packed { uint8 a; uint16 b; address c; bytes4 d; bool e; uint256[130] w; }

    Big internal big;
    Dyn internal dyn;
    Packed internal packed;
    uint256[] internal words;
    uint24[] internal lanes;
    bytes internal data;
    Big[] internal bigs;
    bool[] internal flags;

    function toStorageBig() external returns (uint256, uint256, uint256, uint64) {
        big.v[7] = 9;
        Big memory m;
        m.v[0] = 1;
        m.v[149] = 2;
        m.tag = 3;
        big = m;
        return (big.v[0], big.v[7], big.v[149], big.tag);
    }

    function toStorageWords() external returns (uint256, uint256, uint256) {
        for (uint256 i = 0; i < 135; i++) words.push(i + 1000);
        uint256[] memory m = new uint256[](130);
        m[0] = 1;
        m[129] = 2;
        words = m;
        return (words.length, words[0], words[129]);
    }

    function toStorageLanes() external returns (uint256, uint24, uint24, uint24) {
        for (uint24 i = 0; i < 150; i++) lanes.push(i + 1);
        uint24[] memory m = new uint24[](140);
        m[0] = 0x123456;
        m[9] = 0xabcdef;
        m[139] = 7;
        lanes = m;
        return (lanes.length, lanes[0], lanes[9], lanes[139]);
    }

    function toStorageBytes() external returns (uint256, bytes1, bytes1) {
        bytes memory m = new bytes(4100);
        m[0] = 0x01;
        m[4099] = 0x07;
        data = m;
        return (data.length, data[0], data[4099]);
    }

    function toStorageDyn() external returns (uint256, uint256, uint256, bytes1, uint16) {
        Dyn memory m;
        m.d = new uint256[](130);
        m.b = new bytes(4100);
        m.small = 4;
        m.d[129] = 6;
        m.b[4099] = 0x08;
        dyn = m;
        return (dyn.d.length, dyn.d[129], dyn.b.length, dyn.b[4099], dyn.small);
    }

    function toStoragePacked() external returns (uint8, uint16, address, bytes4, bool, uint256) {
        Packed memory m;
        m.a = 1;
        m.b = 2;
        m.c = address(0x1234);
        m.d = 0xdeadbeef;
        m.e = true;
        m.w[129] = 5;
        packed = m;
        return (packed.a, packed.b, packed.c, packed.d, packed.e, packed.w[129]);
    }

    function fromStorageBig() external returns (uint256, uint256, uint64) {
        big.v[1] = 11;
        big.v[149] = 12;
        big.tag = 13;
        Big memory m = big;
        big.v[1] = 0;
        return (m.v[1], m.v[149], m.tag);
    }

    function fromStorageDyn() external returns (uint256, uint256, uint256, bytes1, uint16) {
        for (uint256 i = 0; i < 130; i++) dyn.d.push(i + 3);
        dyn.b = new bytes(4100);
        dyn.b[4099] = 0x09;
        dyn.small = 10;
        Dyn memory m = dyn;
        return (m.d.length, m.d[129], m.b.length, m.b[4099], m.small);
    }

    function fromStoragePacked() external returns (uint8, uint16, address, bytes4, bool, uint256) {
        packed.a = 21;
        packed.b = 22;
        packed.c = address(0x5678);
        packed.d = 0x01020304;
        packed.e = true;
        packed.w[129] = 23;
        Packed memory m = packed;
        return (m.a, m.b, m.c, m.d, m.e, m.w[129]);
    }

    function fromStorageList() external returns (uint256, uint256, uint64) {
        bigs.push();
        bigs[0].v[149] = 31;
        bigs[0].tag = 32;
        Big[] memory m = bigs;
        return (m.length, m[0].v[149], m[0].tag);
    }

    function pushMemory() external returns (uint256, uint256, uint64) {
        Big memory m;
        m.v[149] = 51;
        m.tag = 52;
        bigs.push(m);
        return (bigs.length, bigs[1].v[149], bigs[1].tag);
    }

    // A struct constructor's `new` arguments over 4 KB, a constant and a run-time count.
    function toStorageConstructed(uint256 n) external returns (uint256, uint256, uint256, bytes1, uint16) {
        Dyn memory m = Dyn(new uint256[](130), new bytes(n), 7);
        m.d[129] = 71;
        m.b[n - 1] = 0x72;
        dyn = m;
        return (dyn.d.length, dyn.d[129], dyn.b.length, dyn.b[n - 1], dyn.small);
    }

    function toStorageConstructedDirect(uint256 n) external returns (uint256, uint256, uint16) {
        dyn = Dyn(new uint256[](n), new bytes(4100), 8);
        return (dyn.d.length, dyn.b.length, dyn.small);
    }

    function toStorageFlags() external returns (uint256, bool, bool, bool, bool) {
        bool[] memory m = new bool[](140);
        m[0] = true;
        m[33] = true;
        m[139] = true;
        flags = m;
        return (flags.length, flags[0], flags[1], flags[33], flags[139]);
    }
}
