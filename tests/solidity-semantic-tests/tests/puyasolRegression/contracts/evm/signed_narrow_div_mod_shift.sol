// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

// Signed `/`, `%` and `>>` of at most 64 bits, which run in uint64 arithmetic on the sign-extended carriers: run-time
// operands (a shared helper) and constants (inline), checked and unchecked, every width class (8, 40 and 64 bits).
contract SignedNarrowDivModShift {
    function divMod8(int8[] calldata a, int8[] calldata b) external pure
        returns (int8[] memory q, int8[] memory r, int8[] memory w)
    {
        q = new int8[](a.length);
        r = new int8[](a.length);
        w = new int8[](a.length);
        for (uint256 i; i < a.length; ++i) {
            r[i] = a[i] % b[i];
            unchecked { w[i] = a[i] / b[i]; }
            if (!(a[i] == type(int8).min && b[i] == -1)) q[i] = a[i] / b[i];
        }
    }

    function divMod40(int40[] calldata a, int40[] calldata b) external pure
        returns (int40[] memory q, int40[] memory r, int40[] memory w)
    {
        q = new int40[](a.length);
        r = new int40[](a.length);
        w = new int40[](a.length);
        for (uint256 i; i < a.length; ++i) {
            r[i] = a[i] % b[i];
            unchecked { w[i] = a[i] / b[i]; }
            if (!(a[i] == type(int40).min && b[i] == -1)) q[i] = a[i] / b[i];
        }
    }

    function divMod64(int64[] calldata a, int64[] calldata b) external pure
        returns (int64[] memory q, int64[] memory r, int64[] memory w)
    {
        q = new int64[](a.length);
        r = new int64[](a.length);
        w = new int64[](a.length);
        for (uint256 i; i < a.length; ++i) {
            r[i] = a[i] % b[i];
            unchecked { w[i] = a[i] / b[i]; }
            if (!(a[i] == type(int64).min && b[i] == -1)) q[i] = a[i] / b[i];
        }
    }

    function sar8(int8[] calldata a, uint256[] calldata s) external pure returns (int8[] memory r) {
        r = new int8[](a.length);
        for (uint256 i; i < a.length; ++i) r[i] = a[i] >> s[i];
    }

    function sar40(int40[] calldata a, uint256[] calldata s) external pure returns (int40[] memory r) {
        r = new int40[](a.length);
        for (uint256 i; i < a.length; ++i) r[i] = a[i] >> s[i];
    }

    function sar64(int64[] calldata a, uint256[] calldata s) external pure returns (int64[] memory r) {
        r = new int64[](a.length);
        for (uint256 i; i < a.length; ++i) r[i] = a[i] >> s[i];
    }

    function constants8(int8 a) external pure returns (int8[8] memory r) {
        r = [a / 2, a / -3, a % 3, a % -1, a >> 1, a >> 7, a >> 8, a >> 300];
    }

    function constants40(int40 a) external pure returns (int40[8] memory r) {
        r = [a / 2, a / -3, a % 3, a % -1, a >> 1, a >> 39, a >> 40, a >> 300];
    }

    function constants64(int64 a) external pure returns (int64[8] memory r) {
        r = [a / 2, a / -3, a % 3, a % -1, a >> 1, a >> 63, a >> 64, a >> 300];
    }

    function compound(int40 a, int40 b, uint8 s) external pure returns (int40 q, int40 r, int40 t) {
        q = a;
        q /= b;
        r = a;
        r %= b;
        t = a;
        t >>= s;
    }

    function negateByMinusOne8(int8 a) external pure returns (int8) { return a / -1; }
    function divide8(int8 a, int8 b) external pure returns (int8) { return a / b; }
    function divide64(int64 a, int64 b) external pure returns (int64) { return a / b; }
    function wrapDivide64(int64 a, int64 b) external pure returns (int64) { unchecked { return a / b; } }
}
