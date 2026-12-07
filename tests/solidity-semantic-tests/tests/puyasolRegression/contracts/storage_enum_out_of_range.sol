// SPDX-License-Identifier: MIT
pragma solidity ^0.8.24;

// An enum value outside its type's range that is already in storage: assembly writes it here, as an upgrade that
// removed members of the enum would leave it.
contract StorageEnumOutOfRange {
    enum E { A, B, C }
    struct S { E e; uint8 x; }

    E single;                   // slot 0
    uint256 gap;                // slot 1
    S pair;                     // slot 2: e in the low byte, x in the next
    E[] list;                   // slot 3
    mapping(uint256 => E) map;  // slot 4
    E public getter;            // slot 5

    // 7 in every enum but list[1], which is B; pair.x is 5.
    function setup() external {
        list.push(E.A);
        list.push(E.B);
        assembly {
            sstore(single.slot, 7)
            sstore(pair.slot, 0x0507)
            mstore(0, list.slot)
            sstore(keccak256(0, 32), 0x0107)
            mstore(0, 1)
            mstore(32, map.slot)
            sstore(keccak256(0, 64), 7)
            sstore(getter.slot, 7)
        }
    }

    function ignore(E) internal pure returns (uint256) { return 5; }

    // The value read is used.
    function converted() external view returns (uint256) { return uint256(single); }
    function compared() external view returns (uint256) { return single == E.B ? 1 : 2; }
    function returned() external view returns (E) { return single; }
    function encoded() external view returns (uint256) { return abi.encode(single).length; }
    function memberCompared() external view returns (uint256) { return pair.e == E.A ? 1 : 2; }
    function localConverted() external view returns (uint256) { E l = single; return uint256(l); }
    function localCompared() external view returns (uint256) { E l = single; return l == E.A ? 1 : 2; }
    function structToMemory() external view returns (uint256) { S memory t = pair; return 1; }
    function structToMemoryNeighbour() external view returns (uint256) { S memory t = pair; return t.x; }
    function arrayToMemory() external view returns (uint256) { E[] memory a = list; return a.length; }

    // The value read is kept, copied or handed to a function that ignores it.
    function statement() external view returns (uint256) { single; return 1; }
    function kept() external view returns (uint256) { E l = single; return 1; }
    function keptFromMapping() external view returns (uint256) { E l = map[1]; return 1; }
    function keptFromArray() external view returns (uint256) { E l = list[0]; return 1; }
    function keptFromStorageStruct() external view returns (uint256) { S storage p = pair; E l = p.e; return 1; }
    function copiedLocal() external view returns (uint256) { E l = single; E k = l; return 1; }
    function passedIgnored() external view returns (uint256) { return ignore(single); }
    function localPassedIgnored() external view returns (uint256) { E l = single; return ignore(l); }

    // What shares a storage word with the value, and writes over it.
    function neighbour() external view returns (uint256) { return pair.x; }
    function validElement() external view returns (uint256) { return list[1] == E.B ? 1 : 2; }
    function writeNeighbour() external returns (uint256 r) { pair.x = 9; assembly { r := sload(pair.slot) } }
    function overwrite() external returns (uint256 r) { single = E.B; assembly { r := sload(single.slot) } }
    function clear() external returns (uint256 r) { delete pair; assembly { r := sload(pair.slot) } }
}
