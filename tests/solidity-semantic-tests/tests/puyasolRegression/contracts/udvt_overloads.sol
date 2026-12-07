// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;
type UD60x18 is uint256;
type SD59x18 is int256;
contract UdvtOverloads {
    function f(uint8 x) external pure returns (uint256) { return x + 1; }
    function f(uint64 x) external pure returns (uint256) { return x + 2; }
    function g(int256 x) external pure returns (int256) { return x - 1; }
    function g(uint256 x) external pure returns (uint256) { return x + 1; }
    function h(UD60x18 x) external pure returns (uint256) { return UD60x18.unwrap(x); }
    function h(SD59x18 x) external pure returns (uint256) { return uint256(SD59x18.unwrap(x)); }
}
