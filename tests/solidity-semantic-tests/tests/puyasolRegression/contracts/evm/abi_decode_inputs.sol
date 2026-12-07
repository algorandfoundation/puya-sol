// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// abi.decode of inputs solc accepts (trailing data, tails shared by two parameters, an offset into the head, final
// bytes without padding) and of inputs it rejects (dirty narrow values, offsets at and past the end, lengths of 2^59
// and more, truncated heads and tails).
enum Color { Red, Green, Blue }
struct T { bool x; string y; }
struct S { uint8 a; bytes b; int32[] c; T t; Color k; }
struct P { int8 a; uint16 b; bytes3 c; address d; }
contract AbiDecodeInputs {
    function d1(bytes memory data) external pure returns (bytes memory) { (uint8 a, bytes memory b, int16[] memory c) = abi.decode(data, (uint8, bytes, int16[])); return abi.encode(a, b, c); }
    function d2(bytes memory data) external pure returns (bytes memory) { S memory s = abi.decode(data, (S)); return abi.encode(s); }
    function d3(bytes memory data) external pure returns (uint256, string memory, uint256) { (S[] memory s, T[2] memory t) = abi.decode(data, (S[], T[2])); return (s.length, t[1].y, s.length > 0 ? s[s.length - 1].c.length : 99); }
    function d4(bytes memory data) external pure returns (bytes memory) { (bool[] memory a, bytes4 b, address c, Color k, P memory p) = abi.decode(data, (bool[], bytes4, address, Color, P)); return abi.encode(a, b, c, k, p); }
    function d5(bytes memory data) external pure returns (bytes memory) { (string[] memory a, uint8[][] memory b) = abi.decode(data, (string[], uint8[][])); return abi.encode(a, b); }
    function d6(bytes memory data) external pure returns (uint256) { uint256[3] memory a = abi.decode(data, (uint256[3])); return a[0] + a[1] + a[2]; }
    function d7(bytes memory data) external pure returns (int8, bytes3, bool) { return abi.decode(data, (int8, bytes3, bool)); }
    function d8(bytes calldata data) external pure returns (bytes memory) { (bytes memory a, string memory b) = abi.decode(data, (bytes, string)); return abi.encode(a, b); }
    function d9(bytes memory data) external pure returns (uint256) { uint256[] memory a = abi.decode(data, (uint256[])); return a.length; }
    function d10(bytes memory data) external pure returns (bytes memory) { (P[] memory p, int64[2][] memory q) = abi.decode(data, (P[], int64[2][])); return abi.encode(p, q); }
}
