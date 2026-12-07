// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

/// `arr.push() = v` used as a value is `v` (converted to the element type).
contract PushAssignmentValue {
    struct Item { uint256 a; uint256 b; }

    uint256[] a;
    uint8[] s8;
    int16[] i16;
    bytes32[] b32;
    bool[] flags;
    bytes blob;
    Item[] items;

    function idf(uint256 x) internal pure returns (uint256) { return x + 1; }

    function word() external returns (uint256) { delete a; uint256 v = a.push() = 9; return v; }
    function narrow() external returns (uint8, uint8) { delete s8; uint8 v = s8.push() = 7; return (v, s8[0]); }
    function signedNarrow() external returns (int16) { delete i16; return i16.push() = -3; }
    function fixedBytes() external returns (bytes32) { delete b32; bytes32 x = b32.push() = bytes32(uint256(5)); return x; }
    function flag() external returns (bool, uint256) { delete flags; bool v = flags.push() = true; return (v, flags.length); }
    function byteElement() external returns (bytes1, uint256) { delete blob; bytes1 v = blob.push() = 0x41; return (v, blob.length); }
    function chained() external returns (uint256) {
        delete a;
        a.push(1);
        uint256 t = a[0] = a.push() = 5;
        return t + a[0] * 10 + a[1] * 100;
    }
    function argument(uint256 x) external returns (uint256) { delete a; return idf(a.push() = x); }
    function statement(uint256 x) external returns (uint256, uint256) { delete a; a.push() = x; return (a.length, a[0]); }
    function compound() external returns (uint256, uint256) {
        delete a;
        uint256 v = (a.push() += 3);
        uint256 w = a.push()++;
        return (v, w);
    }
    function structElement() external returns (uint256, uint256, uint256) {
        delete items;
        Item storage item = items.push() = Item(3, 4);
        item.b = 6;
        return (items.length, items[0].a, items[0].b);
    }
}
