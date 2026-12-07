// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;
// Reference, getter and selector shapes.

// A storage string reference consumed as a value reads its content.
contract K {
    mapping(string => uint) public m; string[] public names;
    event Named(string);
    error E(string);
    function add(string calldata n) external { names.push(n); }
    function f(uint i) external { string storage s = names[i]; m[s] = 1; }
    function g(string calldata k) external view returns (uint) { return m[k]; }
    function r(uint i) external view { string storage s = names[i]; revert E(s); }
    function e(uint i) external { string storage s = names[i]; emit Named(s); }
    function enc(uint i) external view returns (bytes memory) { string storage s = names[i]; return abi.encode(s); }
}

// UDVT wrap of a narrower signed value sign-extends.
type I256 is int256; type I128 is int128;
contract W {
    function w256(int8 x) external pure returns (int256) { return I256.unwrap(I256.wrap(x)); }
    function w128(int8 x) external pure returns (int128) { return I128.unwrap(I128.wrap(x)); }
}

// Chained / nested reference assignment keeps aliasing.
contract A {
    function v() external pure returns (uint) {
        uint[] memory a; uint[] memory b; uint[] memory c = new uint[](1);
        a = b = c; b[0] = 1; a[0] = 9; return c[0];
    }
    function t() external pure returns (uint) {
        uint[] memory a; uint[] memory b = new uint[](1);
        (a = b)[0] = 5; return b[0];
    }
}

// interfaceId of an abstract contract with a public-variable getter equals the
// interface spelling the same functions (the getter's selector is built like a function's).
abstract contract I { uint public x; function f(uint) external virtual returns (uint); }
interface J { function x() external view returns (uint); function f(uint) external returns (uint); }
contract InterfaceIdGetter {
    function same() external pure returns (bool) { return type(I).interfaceId == type(J).interfaceId; }
}

// EVM profile: a [selector]-only call dispatches.
contract D {
    uint public hits;
    function zero() external pure returns (uint) { return 7; }
    function one(uint v) external pure returns (uint) { return v; }
    fallback() external { hits += 1; }
}

// One encoding of an int8 value, computed or constant.
contract V {
    event E(int8 v);
    function f(int8 a, int8 b) public { emit E(a + b); emit E(int8(-2)); }
    function g(int8 a) public pure returns (int8) { return -a; }
}
