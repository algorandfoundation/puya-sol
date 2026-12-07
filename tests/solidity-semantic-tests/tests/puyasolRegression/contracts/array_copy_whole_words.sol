// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// After an array is copied into storage, every word of the destination holds the elements and zeros: solc builds
// each word it writes from zero, whatever the word held, and zeroes the words the copy leaves behind. Each `run`
// puts ones in every byte of a word of the destination (or of the source), makes one copy, delete or pop, and
// answers a word read back with sload.
abstract contract Words {
    function dirty(uint256 slot) internal {
        assembly { sstore(slot, not(0)) }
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

// 301 elements of uint128 are 4,816 bytes; the last word holds one of them.
contract ConvertLarge is Words {
    uint64[301] src;
    uint128[301] dst;

    function run() external returns (uint256) {
        uint256 last;
        assembly { last := add(dst.slot, 150) }
        src[0] = 7;
        src[300] = 9;
        dirty(last);
        dst = src;
        return word(last);
    }
}

contract ConvertSmall is Words {
    uint8[20] src;
    uint16[20] dst;

    function run() external returns (uint256) {
        uint256 last;
        assembly { last := add(dst.slot, 1) }
        src[0] = 7;
        src[19] = 9;
        dirty(last);
        dst = src;
        return word(last);
    }
}

// uint24 leaves two bytes of each word unused: 5 elements use 15 of the 30 bytes ten would.
contract ConvertOdd is Words {
    uint8[5] src;
    uint24[5] dst;

    function run() external returns (uint256) {
        uint256 last;
        assembly { last := dst.slot }
        src[0] = 7;
        src[4] = 9;
        dirty(last);
        dst = src;
        return word(last);
    }
}

contract SameLargeDirtySource is Words {
    uint128[301] src;
    uint128[301] dst;

    function run() external returns (uint256) {
        uint256 from;
        uint256 last;
        assembly { from := add(src.slot, 150) last := add(dst.slot, 150) }
        dirty(from);
        src[0] = 7;
        src[300] = 9;
        dst = src;
        return word(last);
    }
}

contract SameSmallDirtySource is Words {
    uint16[20] src;
    uint16[20] dst;

    function run() external returns (uint256) {
        uint256 from;
        uint256 last;
        assembly { from := add(src.slot, 1) last := add(dst.slot, 1) }
        dirty(from);
        src[0] = 7;
        src[19] = 9;
        dst = src;
        return word(last);
    }
}

contract SameOddDirtySource is Words {
    uint24[5] src;
    uint24[5] dst;

    function run() external returns (uint256) {
        uint256 from;
        uint256 last;
        assembly { from := src.slot last := dst.slot }
        dirty(from);
        src[0] = 7;
        src[4] = 9;
        dst = src;
        return word(last);
    }
}

contract SameLargeDirtyTarget is Words {
    uint128[301] src;
    uint128[301] dst;

    function run() external returns (uint256) {
        uint256 last;
        assembly { last := add(dst.slot, 150) }
        src[0] = 7;
        src[300] = 9;
        dirty(last);
        dst = src;
        return word(last);
    }
}

contract SameSmallDirtyTarget is Words {
    uint16[20] src;
    uint16[20] dst;

    function run() external returns (uint256) {
        uint256 last;
        assembly { last := add(dst.slot, 1) }
        src[0] = 7;
        src[19] = 9;
        dirty(last);
        dst = src;
        return word(last);
    }
}

contract MemoryLarge is Words {
    uint128[301] dst;

    function run() external returns (uint256) {
        uint256 last;
        assembly { last := add(dst.slot, 150) }
        uint128[301] memory m;
        m[0] = 7;
        m[300] = 9;
        dirty(last);
        dst = m;
        return word(last);
    }
}

contract MemorySmall is Words {
    uint16[20] dst;

    function run() external returns (uint256) {
        uint256 last;
        assembly { last := add(dst.slot, 1) }
        uint16[20] memory m;
        m[0] = 7;
        m[19] = 9;
        dirty(last);
        dst = m;
        return word(last);
    }
}

contract MemoryConvertSmall is Words {
    uint16[20] dst;

    function run() external returns (uint256) {
        uint256 last;
        assembly { last := add(dst.slot, 1) }
        uint8[20] memory m;
        m[0] = 7;
        m[19] = 9;
        dirty(last);
        dst = m;
        return word(last);
    }
}

contract CalldataSmall is Words {
    uint16[20] dst;

    function run(uint16[20] calldata c) external returns (uint256) {
        uint256 last;
        assembly { last := add(dst.slot, 1) }
        dirty(last);
        dst = c;
        return word(last);
    }
}

contract DeleteLarge is Words {
    uint128[301] dst;

    function run() external returns (uint256) {
        uint256 last;
        assembly { last := add(dst.slot, 150) }
        dst[300] = 9;
        dirty(last);
        delete dst;
        return word(last);
    }
}

contract DeleteSmall is Words {
    uint16[20] dst;

    function run() external returns (uint256) {
        uint256 last;
        assembly { last := add(dst.slot, 1) }
        dst[19] = 9;
        dirty(last);
        delete dst;
        return word(last);
    }
}

// A dynamic array: its data starts at keccak256(slot); 20 elements of uint16 end in the second word.
contract DynamicConvert is Words {
    uint8[] src;
    uint16[] dst;

    function run() external returns (uint256) {
        for (uint256 i = 0; i < 20; i++) src.push(uint8(i + 1));
        uint256 last;
        assembly {
            mstore(0, dst.slot)
            last := add(keccak256(0, 32), 1)
        }
        dirty(last);
        dst = src;
        return word(last);
    }
}

contract DynamicSameDirtySource is Words {
    uint16[] src;
    uint16[] dst;

    function run() external returns (uint256) {
        for (uint256 i = 0; i < 20; i++) src.push(uint16(i + 1));
        uint256 from;
        uint256 last;
        assembly {
            mstore(0, src.slot)
            from := add(keccak256(0, 32), 1)
            mstore(0, dst.slot)
            last := add(keccak256(0, 32), 1)
        }
        uint256 kept = word(from);
        assembly { sstore(from, or(kept, shl(64, not(0)))) }
        dst = src;
        return word(last);
    }
}

// 25 elements of uint24: two full words and five elements in the third. The first word is answered.
contract ConvertOddFull is Words {
    uint8[25] src;
    uint24[25] dst;

    function run() external returns (uint256) {
        uint256 first;
        assembly { first := dst.slot }
        src[0] = 7;
        src[9] = 9;
        dirty(first);
        dst = src;
        return word(first);
    }
}

contract SameOddFullDirtySource is Words {
    uint24[25] src;
    uint24[25] dst;

    function run() external returns (uint256) {
        uint256 from;
        uint256 first;
        assembly { from := src.slot first := dst.slot }
        dirty(from);
        src[0] = 7;
        src[9] = 9;
        dst = src;
        return word(first);
    }
}

contract SameOddFullDirtyTarget is Words {
    uint24[25] src;
    uint24[25] dst;

    function run() external returns (uint256) {
        uint256 first;
        assembly { first := dst.slot }
        src[0] = 7;
        src[9] = 9;
        dirty(first);
        dst = src;
        return word(first);
    }
}

// 1,400 elements of uint24 are 4,200 bytes: a copy that does not fit one AVM value.
contract SameOddLargeDirtySource is Words {
    uint24[1400] src;
    uint24[1400] dst;

    function run() external returns (uint256) {
        uint256 from;
        uint256 first;
        assembly { from := src.slot first := dst.slot }
        dirty(from);
        src[0] = 7;
        src[9] = 9;
        dst = src;
        return word(first);
    }
}

contract MemoryOddFull is Words {
    uint24[25] dst;

    function run() external returns (uint256) {
        uint256 first;
        assembly { first := dst.slot }
        uint24[25] memory m;
        m[0] = 7;
        m[9] = 9;
        dirty(first);
        dst = m;
        return word(first);
    }
}

// Dynamic arrays of uint16: 20 elements end in the second data word, 40 in the third.
contract DynamicSameDirtyTarget is Words {
    uint16[] src;
    uint16[] dst;

    function run() external returns (uint256) {
        for (uint256 i = 0; i < 20; i++) src.push(uint16(i + 1));
        uint256 last;
        assembly {
            mstore(0, dst.slot)
            last := add(keccak256(0, 32), 1)
        }
        dirty(last);
        dst = src;
        return word(last);
    }
}

contract DynamicShrink is Words {
    uint16[] src;
    uint16[] dst;

    function run(uint256 which) external returns (uint256) {
        for (uint256 i = 0; i < 20; i++) src.push(uint16(i + 1));
        for (uint256 i = 0; i < 40; i++) dst.push(uint16(0x100 + i));
        uint256 data;
        assembly {
            mstore(0, dst.slot)
            data := keccak256(0, 32)
        }
        dst = src;
        return word(data + which);
    }
}

contract DynamicPop is Words {
    uint16[] dst;

    function run() external returns (uint256) {
        for (uint256 i = 0; i < 20; i++) dst.push(uint16(0x100 + i));
        uint256 last;
        assembly {
            mstore(0, dst.slot)
            last := add(keccak256(0, 32), 1)
        }
        dst.pop();
        dst.pop();
        return word(last);
    }
}

// An address fills 20 of a word's 32 bytes: every word has bytes no element uses.
contract AddressSameDirtySource is Words {
    address[5] src;
    address[5] dst;

    function run() external returns (uint256) {
        uint256 from;
        uint256 first;
        assembly { from := src.slot first := dst.slot }
        dirty(from);
        src[0] = address(0x1234);
        dst = src;
        return word(first);
    }
}

contract AddressSameDirtyTarget is Words {
    address[5] src;
    address[5] dst;

    function run() external returns (uint256) {
        uint256 first;
        assembly { first := dst.slot }
        src[0] = address(0x1234);
        dirty(first);
        dst = src;
        return word(first);
    }
}

contract AddressDynamicDirtySource is Words {
    address[] src;
    address[] dst;

    function run() external returns (uint256) {
        src.push(address(0x1234));
        src.push(address(0x5678));
        uint256 from;
        uint256 first;
        assembly {
            mstore(0, src.slot)
            from := keccak256(0, 32)
            mstore(0, dst.slot)
            first := keccak256(0, 32)
        }
        dirty(from);
        src[0] = address(0x1234);
        dst = src;
        return word(first);
    }
}

// 40 bytes: the long form, two data words; the second holds 8 bytes.
contract BytesDirtyTarget is Words {
    bytes src;
    bytes dst;

    function run() external returns (uint256) {
        src = hex"0102030405060708091011121314151617181920212223242526272829303132333435363738394041";
        uint256 last;
        assembly {
            mstore(0, dst.slot)
            last := add(keccak256(0, 32), 1)
        }
        dirty(last);
        dst = src;
        return word(last);
    }
}

contract BytesMemoryDirtyTarget is Words {
    bytes dst;

    function run() external returns (uint256) {
        bytes memory m = hex"0102030405060708091011121314151617181920212223242526272829303132333435363738394041";
        uint256 last;
        assembly {
            mstore(0, dst.slot)
            last := add(keccak256(0, 32), 1)
        }
        dirty(last);
        dst = m;
        return word(last);
    }
}

contract CalldataDynamic is Words {
    uint16[] dst;

    function run(uint16[] calldata c) external returns (uint256) {
        uint256 last;
        assembly { last := dst.slot }
        last = data(last) + 1;
        dirty(last);
        dst = c;
        return word(last);
    }
}

contract MemoryDynamic is Words {
    uint16[] dst;

    function run() external returns (uint256) {
        uint256 last;
        assembly { last := dst.slot }
        last = data(last) + 1;
        uint16[] memory m = new uint16[](20);
        m[0] = 7;
        m[19] = 9;
        dirty(last);
        dst = m;
        return word(last);
    }
}

// One element per word that does not fill it: 17 of the 32 bytes.
contract WideSame is Words {
    uint136[3] src;
    uint136[3] dst;

    function run() external returns (uint256) {
        uint256 first;
        assembly { first := dst.slot }
        src[0] = 7;
        dirty(first);
        dst = src;
        return word(first);
    }
}

contract WideConvert is Words {
    uint8[3] src;
    uint136[3] dst;

    function run() external returns (uint256) {
        uint256 first;
        assembly { first := dst.slot }
        src[0] = 7;
        dirty(first);
        dst = src;
        return word(first);
    }
}

// The destination is longer than the source: 40 elements in three words, 20 copied.
contract LongerTarget is Words {
    uint16[20] src;
    uint16[40] dst;

    function run(uint256 which) external returns (uint256) {
        uint256 base;
        assembly { base := dst.slot }
        src[0] = 7;
        src[19] = 9;
        dirty(base + 1);
        dirty(base + 2);
        dst = src;
        return word(base + which);
    }
}

contract LongerTargetConvert is Words {
    uint8[20] src;
    uint16[40] dst;

    function run(uint256 which) external returns (uint256) {
        uint256 base;
        assembly { base := dst.slot }
        src[0] = 7;
        src[19] = 9;
        dirty(base + 1);
        dirty(base + 2);
        dst = src;
        return word(base + which);
    }
}

// Three elements: the unrolled form of a short fixed array.
contract ShortSame is Words {
    uint64[3] src;
    uint64[3] dst;

    function run() external returns (uint256) {
        uint256 first;
        assembly { first := dst.slot }
        src[0] = 7;
        src[2] = 9;
        dirty(first);
        dst = src;
        return word(first);
    }
}

contract ShortMemory is Words {
    uint64[3] dst;

    function run() external returns (uint256) {
        uint256 first;
        assembly { first := dst.slot }
        uint64[3] memory m = [uint64(7), 0, 9];
        dirty(first);
        dst = m;
        return word(first);
    }
}

contract ShortConvert is Words {
    uint32[3] src;
    uint64[3] dst;

    function run() external returns (uint256) {
        uint256 first;
        assembly { first := dst.slot }
        src[0] = 7;
        src[2] = 9;
        dirty(first);
        dst = src;
        return word(first);
    }
}

// The array is a struct's member: the struct is copied member by member, its array as an array.
contract StructMember is Words {
    struct Holder {
        uint256 before;
        uint16[20] values;
    }

    Holder src;
    Holder dst;

    function run() external returns (uint256) {
        uint256 last;
        assembly { last := add(dst.slot, 2) }
        src.values[0] = 7;
        src.values[19] = 9;
        dirty(last);
        dst = src;
        return word(last);
    }
}

contract BoolArray is Words {
    bool[40] src;
    bool[40] dst;

    function run() external returns (uint256) {
        uint256 last;
        assembly { last := add(dst.slot, 1) }
        src[0] = true;
        src[39] = true;
        dirty(last);
        dst = src;
        return word(last);
    }
}

contract PushedArray is Words {
    uint16[20][] rows;
    uint16[20] src;

    function run() external returns (uint256) {
        uint256 last;
        assembly { last := rows.slot }
        last = data(last) + 1;
        src[0] = 7;
        src[19] = 9;
        dirty(last);
        rows.push(src);
        return word(last);
    }
}
