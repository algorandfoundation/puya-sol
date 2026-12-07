// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

/// bytesN operators with an integer literal operand (solc converts the
/// literal to bytesN): comparisons, bitwise and compound forms.
contract BytesLiteralOps {
    bytes data = hex"aa00ff";

    function cmp(bytes1 a, bytes4 b, bytes32 c) external pure returns (uint256 r) {
        if (a == 0xaa) r |= 1;
        if (a >= 0xaa) r |= 2;
        if (a != 0x00) r |= 4;
        if (a < 0x80) r |= 8;
        if (a <= 0x80) r |= 16;
        if (b == 0x12345678) r |= 32;
        if (b > 0x12000000) r |= 64;
        if (c == 0) r |= 128;
        if (b != 0) r |= 256;
    }

    function bits(bytes1 a, bytes4 b) external pure returns (bytes1, bytes4, bytes4, bytes1) {
        return (a | 0x01, b & 0xff00ff00, b ^ 0x0f0f0f0f, a & 0xf0);
    }

    function compound(bytes1 a, bytes4 b) external pure returns (bytes1, bytes4) {
        a |= 0x01;
        a ^= 0x10;
        b &= 0x00ffff00;
        b |= 0x01000000;
        return (a, b);
    }

    function element(uint256 i) external returns (bytes memory, bool, bool) {
        bytes memory m = hex"10203040";
        m[i] |= 0x01;
        m[i + 1] &= 0x0f;
        m[i + 2] ^= 0xff;
        data[i] |= 0x05;
        return (m, m[i] == 0x11, data[i] == 0xaf);
    }
}
