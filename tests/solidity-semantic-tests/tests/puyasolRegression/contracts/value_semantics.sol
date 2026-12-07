// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

contract EbSignedDivWrap {
    function d8(int8 a, int8 b) external pure returns (int16) { unchecked { return a / b; } }
    function d40(int40 a, int40 b) external pure returns (int64) { unchecked { return a / b; } }
    function d64(int64 a, int64 b) external pure returns (int256) { unchecked { return a / b; } }
    function d128(int128 a, int128 b) external pure returns (int256) { unchecked { return a / b; } }
    function d200(int200 a, int200 b) external pure returns (int256) { unchecked { return a / b; } }
    function c128(int128 a, int128 b) external pure returns (int256) {
        int128 r = a;
        unchecked { r /= b; }
        return r;
    }
}

contract EbShifts {
    function signed(int16 a, int24 b, int256 d, uint8 n) external pure returns (int16, int24, int256, int40, int256) {
        return (a << 4, b >> 3, d << 8, int40(a) << n, d >> 16);
    }
    function unsigned(uint128 c, uint256 e, bytes32 f, uint40 g) external pure returns (uint128, uint256, bytes32, uint40) {
        return (c << 16, e >> 16, f << 8, g << 8);
    }
}

contract EbWrap {
    function pow(uint8 a, uint8 b, uint32 c, uint32 d) external pure returns (uint8, uint32) {
        unchecked { return (a ** b, c ** d); }
    }
    function arith(uint8 a, uint8 b, uint40 c, uint40 d, uint128 e, uint128 f) external pure returns (uint8, uint40, uint128, uint128) {
        unchecked { return (a - b, c * d, e * f, e - f); }
    }
    function widen(int128 a, int64 b, int72 c) external pure returns (int256, int256, int256) {
        return (a, b, c);
    }
}

contract EbOperands {
    function g() external pure returns (uint) { return 1; }
    function h() external pure returns (uint) { return 2; }
    function i1() internal pure returns (uint) { return 1; }
    function i2() internal pure returns (uint) { return 2; }

    function literals(bytes1 a, bytes4 b, bytes32 c) external pure returns (bool, bool, bool, bool, bytes1, bytes4, bytes1) {
        bytes1 r = a;
        r |= 0x01;
        return (a == 0xaa, b == 0x12345678, c != 0, a < 0x80, a & 0xf0, b ^ 0x0f0f0f0f, r);
    }
    function shiftLiteral(bytes4 b) external pure returns (bytes4) {
        b <<= 8;
        b >>= 4;
        return b;
    }
    function order(address x, address y) external view returns (bool, bool, bool, bool) {
        EbOperands self = this;
        return (x < y, x >= y, self == this, self != EbOperands(x));
    }
    function functions(bool pick) external view returns (bool, bool, bool) {
        function() internal pure returns (uint) f = pick ? i1 : i2;
        function() external pure returns (uint) e = pick ? this.g : this.h;
        return (f == i1, e == this.g, e != this.h);
    }
}
