// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

/// Raw storage words around the deletion of a struct. Both solc pipelines
/// leave a mapping member's root word alone; the legacy pipeline also keeps
/// the bytes of a packed word that no member owns, where the IR pipeline
/// zeroes the whole word. Sentinels are written with `sstore` and read back
/// with `sload`, so the words themselves are observed, not member values.
contract StructDeleteWords {
    struct Packed {
        uint64 y;
        uint64 z;
    } // one word, 16 bytes used

    struct WithMap {
        uint256 a;
        mapping(uint256 => uint256) m;
        uint256 b;
    } // three words; word 1 is the mapping root

    struct Inner {
        uint256 a;
        mapping(uint256 => uint256) m;
    }

    struct Outer {
        uint256 x;
        Inner inner;
        uint8 tail;
    } // four words; word 2 is inner.m's root, word 3 holds one byte

    Packed packed;
    WithMap withMap;
    Outer outer;
    Packed[] packedArr;
    Packed[] shorter;
    WithMap[2] mapArr;

    function setWord(uint256 slot, uint256 v) external {
        assembly { sstore(slot, v) }
    }

    function word(uint256 slot) external view returns (uint256 v) {
        assembly { v := sload(slot) }
    }

    function slots() external pure returns (uint256 p, uint256 w, uint256 o, uint256 pa, uint256 ma) {
        assembly {
            p := packed.slot
            w := withMap.slot
            o := outer.slot
            pa := packedArr.slot
            ma := mapArr.slot
        }
    }

    /// Data word 0 of packedArr, at keccak256(slot).
    function arrData() external pure returns (uint256) {
        uint256 s;
        assembly { s := packedArr.slot }
        return uint256(keccak256(abi.encode(s)));
    }

    function seed() external {
        packed = Packed(0x11, 0x22);
        withMap.a = 7;
        withMap.m[1] = 3;
        withMap.b = 9;
        outer.x = 1;
        outer.inner.a = 2;
        outer.inner.m[1] = 4;
        outer.tail = 0xAA;
        packedArr.push(Packed(1, 2));
        packedArr.push(Packed(3, 4));
        shorter.push(Packed(9, 8));
        mapArr[0].a = 5;
        mapArr[0].m[1] = 6;
        mapArr[1].b = 8;
        mapArr[1].m[1] = 10;
    }

    function deletePacked() external {
        delete packed;
    }

    function deleteWithMap() external {
        delete withMap;
    }

    function deleteOuter() external {
        delete outer;
    }

    function popPacked() external {
        packedArr.pop();
    }

    function deleteArr() external {
        delete packedArr;
    }

    /// Assigning a shorter array clears the elements past the new length.
    function assignShorter() external {
        packedArr = shorter;
    }

    function deleteMapArr() external {
        delete mapArr;
    }

    function arrLength() external view returns (uint256) {
        return packedArr.length;
    }

    function mapValues() external view returns (uint256, uint256, uint256, uint256) {
        return (withMap.m[1], outer.inner.m[1], mapArr[0].m[1], mapArr[1].m[1]);
    }

    function values() external view returns (uint64, uint64, uint256, uint256, uint256, uint256, uint8) {
        return (packed.y, packed.z, withMap.a, withMap.b, outer.x, outer.inner.a, outer.tail);
    }
}
