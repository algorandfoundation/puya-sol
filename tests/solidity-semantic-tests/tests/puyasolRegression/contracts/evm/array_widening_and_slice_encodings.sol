// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// Implicit element widening between arrays (unsigned, signed, bool, fixed bytes, fixed to dynamic, calldata to memory,
// memory to storage with the tail cleared); calldata slices through abi.encode and abi.encodePacked; encodeCall with
// converting arguments; decodes of enum, bytes1 and nested narrow arrays.
type Amt is int64;
enum Color { Red, Green, Blue }
interface IT { function tgt(uint256 a, int256 b, bytes calldata c, uint64[] calldata d) external; }
contract ArrayWideningAndSliceEncodings {
    uint256[] ud; int256[3] si; bool[4] bs; bytes8[3] fb; uint64[] u64s; int32[] i32; uint256[5] u5;
    function w1(uint8[] memory a) external returns (uint256[] memory) { ud = a; return ud; }
    function w2(int8[2] memory a) external returns (int256[3] memory) { si[2] = 7; si = a; return si; }
    function w3(bool[2] memory a) external returns (bool[4] memory) { bs[3] = true; bs = a; return bs; }
    function w4(bytes4[2] memory a) external returns (bytes8[3] memory) { fb[2] = 0x1122334455667788; fb = a; return fb; }
    function w5(uint8[3] memory a) external returns (uint64[] memory) { u64s = a; return u64s; }
    function w6(int8[] calldata a) external returns (int32[] memory) { i32 = a; return i32; }
    function w7(uint16[3] calldata a) external returns (uint256[5] memory) { u5[3] = 9; u5[4] = 8; u5 = a; return u5; }
    function w8(uint8[] memory a) external returns (uint256[] memory) { ud.push(1); ud.push(2); ud.push(3); ud = a; return ud; }
    // slices and conversions through the encoders
    function s1(bytes calldata data) external pure returns (bytes memory) { return abi.encode(data[1:5], data[:2], data[3:]); }
    function s2(bytes calldata data) external pure returns (bytes memory) { return abi.encodePacked(data[2:], uint16(7), data[:1]); }
    function s3(uint8 a, int8 b, bytes memory c, uint64[] memory d) external pure returns (bytes memory) { return abi.encodeCall(IT.tgt, (a, b, c, d)); }
    function s4() external pure returns (bytes memory) { return abi.encode(1, -1, "x", true, hex"0102", 0x00000000000000000000000000000000000000A1, type(uint256).max, Color.Blue, Amt.wrap(-5)); }
    function s5() external pure returns (bytes memory, bytes memory, uint256) { return (abi.encode(), abi.encodePacked(), abi.encodeWithSelector(0x01020304).length); }
    function d1(bytes memory data) external pure returns (bytes memory) {
        (Color[] memory a, bytes1[] memory b, int8[2][] memory c, Amt d, IT e) = abi.decode(data, (Color[], bytes1[], int8[2][], Amt, IT));
        return abi.encode(a, b, c, d, e);
    }
}
