// SPDX-License-Identifier: MIT
pragma solidity ^0.8.22;

// abi.encodeCall, encodeWithSelector and encodeWithSignature of one interface function, bytes.concat over their
// results, abi.decode into values and into a struct, and a function with seven results.
interface AI { function f(uint256 a, string calldata b) external returns (bool); }
contract AbiEncodeCallAndDecodeForms {
    struct AS { uint256 a; string s; }
    function e1(uint256 k) external pure returns (bytes memory a) { a = abi.encodeCall(AI.f, (k, "x")); }
    function e2(uint256 k) external pure returns (bytes memory b) { b = abi.encodeWithSelector(AI.f.selector, k, "y"); }
    function e3(uint256 k) external pure returns (bytes memory c) { c = abi.encodeWithSignature("f(uint256,string)", k, "z"); }
    function e4(uint256 k) external pure returns (bytes memory d) { bytes memory a = abi.encodeCall(AI.f, (k, "x")); d = bytes.concat(a, bytes4(0x01020304), abi.encodePacked(k, uint8(1), "s", true)); }
    function d1(bytes calldata data) external pure returns (uint256 x, string memory y) { (x, y) = abi.decode(data, (uint256, string)); }
    function d2(uint256 k) external pure returns (AS memory z) { z = abi.decode(abi.encode(AS(k, "s")), (AS)); }
    function d3(uint256 k) external pure returns (uint256 a, string memory s) { AS memory z = abi.decode(abi.encode(AS(k, "s")), (AS)); a = z.a; s = z.s; }
    function all7(bytes calldata data, uint256 k) external pure returns (bytes memory a, bytes memory b, bytes memory c, bytes memory d, uint256 x, string memory y, AS memory z) {
        a = abi.encodeCall(AI.f, (k, "x")); b = abi.encodeWithSelector(AI.f.selector, k, "y"); c = abi.encodeWithSignature("f(uint256,string)", k, "z");
        d = bytes.concat(a, bytes4(0x01020304), abi.encodePacked(k, uint8(1), "s", true));
        (x, y) = abi.decode(data, (uint256, string)); z = abi.decode(abi.encode(AS(k, "s")), (AS));
    }
    function ret7(uint256 k) external pure returns (bytes memory a, bytes memory b, bytes memory c, bytes memory d, uint256 x, string memory y, AS memory z) {
        a = hex"01"; b = hex"0202"; c = hex"030303"; d = hex"04040404"; x = k; y = "why"; z = AS(k, "s");
    }
}
