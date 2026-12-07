// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// abi.encode of nested and narrow arrays, structs with dynamic members and arrays of them, enums and user-defined
// value types, from memory and from calldata; abi.encodePacked of arrays, narrow signed values and literals;
// encodeWithSelector, encodeWithSignature and encodeCall; hashes of encodings.
enum Color { Red, Green, Blue }
type Price is uint128;
struct T { bool x; string y; }
struct S { uint8 a; bytes b; int32[] c; T t; Color k; }
struct P { int8 a; uint16 b; bytes3 c; address d; }
interface I { function tgt(uint16 a, bytes calldata b, T calldata t) external; }
contract AbiEncodeForms {
    function e1(uint8[][] memory v) external pure returns (bytes memory) { return abi.encode(v); }
    function e2(bool[] memory a, int16[] memory b, bytes[] memory c, string[] memory d) external pure returns (bytes memory) { return abi.encode(a, b, c, d); }
    function e3(S memory s) external pure returns (bytes memory) { return abi.encode(s); }
    function e4(S[] memory s, T[2] memory t) external pure returns (bytes memory) { return abi.encode(s, t); }
    function e5(string[2] memory a, uint8[][2] memory b) external pure returns (bytes memory) { return abi.encode(a, b); }
    function e6(Color c, Price p, P memory q, P[] memory r) external pure returns (bytes memory) { return abi.encode(c, p, q, r); }
    function e7(int256 a, int8 b, bytes4[] memory c, address[] memory d) external pure returns (bytes memory) { return abi.encode(a, b, c, d); }
    function c1(uint8[][] calldata v) external pure returns (bytes memory) { return abi.encode(v); }
    function c3(S calldata s) external pure returns (bytes memory) { return abi.encode(s); }
    function c4(S[] calldata s, T[2] calldata t) external pure returns (bytes memory) { return abi.encode(s, t); }
    function c5(string[2] calldata a, uint8[][2] calldata b) external pure returns (bytes memory) { return abi.encode(a, b); }
    function c6(Color c, Price p, P calldata q, P[] calldata r) external pure returns (bytes memory) { return abi.encode(c, p, q, r); }
    function p1(uint8[] memory a, int16[3] memory b, bool[] memory c, bytes3 d, int24 e, address f, string memory g, bytes memory h) external pure returns (bytes memory) { return abi.encodePacked(a, b, c, d, e, f, g, h); }
    function p2(uint8[] calldata a, int16[3] calldata b, bool[] calldata c, bytes3[] calldata d, address[] calldata f) external pure returns (bytes memory) { return abi.encodePacked(a, b, c, d, f); }
    function p3(Color c, Price p, int8 a, bool b, bytes1 x) external pure returns (bytes memory) { return abi.encodePacked(c, p, a, b, x, "lit", hex"0102"); }
    function s1(uint8 a, string memory b, S memory s) external pure returns (bytes memory) { return abi.encodeWithSelector(0xdeadbeef, a, b, s); }
    function s2(uint8 a, string memory b) external pure returns (bytes memory) { return abi.encodeWithSignature("foo(uint8,string)", a, b); }
    function s3(string memory sig, uint256 a) external pure returns (bytes memory) { return abi.encodeWithSignature(sig, a); }
    function s4(uint16 a, bytes memory b, T memory t) external pure returns (bytes memory) { return abi.encodeCall(I.tgt, (a, b, t)); }
    function h1(uint8 a, int8 b, bytes3 c, bool d, address e) external pure returns (bytes32) { return keccak256(abi.encodePacked(a, b, c, d, e)); }
    function h2(S memory s) external pure returns (bytes32) { return keccak256(abi.encode(s)); }
    function h3(P memory q, int64[2] memory z) external pure returns (bytes32, bytes32) { return (keccak256(abi.encode(q, z)), keccak256(abi.encodePacked(z))); }
}
