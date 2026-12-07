// SPDX-License-Identifier: MIT
pragma solidity ^0.8.21;

// Immutables initialized where they are declared, one from an earlier immutable, from address(this), from a library
// call and from a hash of an encoding.
library L { function sq(uint256 x) internal pure returns (uint256) { return x * x; } }
contract ImmutablesSetAtDeclaration {
    enum E { A, B, C }
    uint256 public immutable A = f(3);
    uint256 public immutable B = L.sq(7) + A;
    bytes32 public immutable H = keccak256(abi.encode(uint256(1), "x"));
    int8 public immutable N = -5;
    E public immutable EN = E.C;
    bool public immutable T = true;
    address public immutable SELF = address(this);
    function f(uint256 x) internal pure returns (uint256) { return x * 7; }
    function g() external view returns (bool) { return SELF == address(this); }
    function all() external view returns (uint256, uint256, bytes32, int8, E, bool) { return (A, B, H, N, EN, T); }
}
