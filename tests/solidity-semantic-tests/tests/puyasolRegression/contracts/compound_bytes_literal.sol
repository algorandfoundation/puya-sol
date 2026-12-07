// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

/// Compound bitwise assignment with a string or hex literal operand: the
/// literal converts to the bytesN target (right-padded) first.
contract CompoundBytesLiteral {
    bytes4 public s = 0x12345678;
    mapping(uint256 => bytes4) public m;
    bytes32 public h;

    function andLiteral() external pure returns (bytes4) { bytes4 b = 0xffffffff; b &= "ab"; return b; }
    function orLiteral() external pure returns (bytes2) { bytes2 b = 0x0f0f; b |= "Z"; return b; }
    function xorHex() external pure returns (bytes2) { bytes2 b = 0x1234; b ^= hex"ff00"; return b; }
    function xorState() external returns (bytes4) { s ^= "a"; return s; }
    function andMapping() external returns (bytes4) { m[1] = 0xf0f0f0f0; m[1] &= "ab"; return m[1]; }
    function xorWide() external returns (bytes32) { h = bytes32(uint256(1)); h ^= "puya"; return h; }
}
