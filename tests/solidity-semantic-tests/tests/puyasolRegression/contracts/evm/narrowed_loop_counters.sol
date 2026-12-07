// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// A loop counter of type uint256 in every expression position where its 256-bit width shows: wrapping arithmetic,
// shifts, conversions, encodings, indices, comparisons and call arguments.
contract NarrowedLoopCounters {
    mapping(uint256 => uint256) m;
    uint256[] st;
    event E(uint256 indexed a, uint256 b);
    function idf(uint256 x) internal pure returns (uint256) { return x; }

    function bitnot() external pure returns (uint256 r) {
        for (uint256 i = 0; i < 3; i++) r ^= ~i;
    }
    function uncheckedSub() external pure returns (uint256 r) {
        for (uint256 i = 0; i < 3; i++) { unchecked { r += i - 1; } }
    }
    function uncheckedSub2() external pure returns (uint256 r) {
        for (uint256 i = 0; i < 2; i++) { unchecked { r = i - 5; } if (r > 100) return r; }
    }
    function uncheckedMul() external pure returns (uint256 r) {
        for (uint256 i = 1; i < 4; i++) { unchecked { r += i * type(uint256).max; } }
    }
    function checkedSubReverts() external pure returns (uint256 r) {
        for (uint256 i = 0; i < 3; i++) r += i - 1;
    }
    function shl() external pure returns (uint256 r) {
        for (uint256 i = 1; i < 4; i++) r += i << 250;
    }
    function shlBy() external pure returns (uint256 r) {
        for (uint256 i = 0; i < 3; i++) r += uint256(1) << (i + 254);
    }
    function shr() external pure returns (uint256 r) {
        for (uint256 i = 0; i < 3; i++) r += type(uint256).max >> i;
    }
    function powBase() external pure returns (uint256 r) {
        for (uint256 i = 0; i < 4; i++) r += i ** 100 % 1000003;
    }
    function powExp() external pure returns (uint256 r) {
        for (uint256 i = 250; i < 256; i++) r ^= 2 ** i;
    }
    function toBytes32() external pure returns (bytes32 r) {
        for (uint256 i = 1; i < 4; i++) r ^= bytes32(i) << (i * 8);
    }
    function narrowCast() external pure returns (uint256 r) {
        for (uint256 i = 254; i < 259; i++) r = r * 1000 + uint8(i);
    }
    function signedCast() external pure returns (int256 r) {
        for (uint256 i = 0; i < 3; i++) r += -int256(i) - 1;
    }
    function ternary(uint256 y) external pure returns (uint256 r) {
        for (uint256 i = 0; i < 3; i++) r += (i == 1 ? i : y);
    }
    function ternary2(uint256 y) external pure returns (uint256 r) {
        for (uint256 i = 0; i < 3; i++) { uint256 t = i > 0 ? y : i; r = r * 7 + t; }
    }
    function tupleAssign() external pure returns (uint256 r) {
        for (uint256 i = 0; i < 3; i++) { (uint256 a, uint256 b) = (i, i + 1); r += a * b; uint256 c; (c, a) = (i, r); r += c + a; }
    }
    function declWrap() external pure returns (uint256 r) {
        for (uint256 i = 0; i < 2; i++) { uint256 j = i; unchecked { j--; } r ^= j; }
    }
    function encode() external pure returns (bytes32 r) {
        for (uint256 i = 0; i < 3; i++) r = keccak256(abi.encode(r, i));
    }
    function encodePacked8() external pure returns (bytes32 r) {
        for (uint256 i = 0; i < 3; i++) r = keccak256(abi.encodePacked(uint8(i), i, r));
    }
    function memArr() external pure returns (uint256 r) {
        uint256[3] memory a;
        for (uint256 i = 0; i < 3; i++) a[i] = i + 10;
        for (uint256 i = 0; i < a.length; i++) r = r * 100 + a[i];
    }
    function dynArr(uint64 n) external pure returns (uint256 r) {
        uint256[] memory a = new uint256[](n);
        for (uint256 i = 0; i < a.length; i++) a[i] = i * i;
        for (uint256 i; i < a.length; i += 2) r = r * 100 + a[i];
    }
    function storageArr() external returns (uint256 r) {
        for (uint256 i = 0; i < 4; i++) st.push(i + 1);
        for (uint256 i = 0; i < st.length; i++) r = r * 10 + st[i];
        for (uint256 i = 0; i < 4; i++) st.pop();
    }
    function mapping_() external returns (uint256 r) {
        for (uint256 i = 0; i < 3; i++) m[i] = ~i;
        for (uint256 i = 0; i < 3; i++) r ^= m[i] + i;
    }
    function ev() external returns (uint256 r) {
        for (uint256 i = 0; i < 2; i++) { emit E(i, ~i); r += i; }
    }
    function bytesIdx() external pure returns (bytes memory b) {
        b = new bytes(4);
        for (uint256 i = 0; i < 4; i++) b[i] = bytes1(uint8(i + 65));
    }
    function addmodmul() external pure returns (uint256 r) {
        for (uint256 i = 1; i < 4; i++) r += addmod(i, type(uint256).max, 7) + mulmod(i, type(uint256).max, 11);
    }
    function divmod() external pure returns (uint256 r) {
        for (uint256 i = 1; i < 4; i++) r = r * 10 + (type(uint256).max / i) % 10 + (7 % i);
    }
    function cmpWide() external pure returns (uint256 r) {
        for (uint256 i = 0; i < 3; i++) { if (i < type(uint256).max - 1) r++; if (i == 2) r += 10; if (type(uint256).max > i) r += 100; }
    }
    function retI(uint64 n) external pure returns (uint256) {
        for (uint256 i = 5; i < n; i++) { if (i == 7) return i; }
        return 0;
    }
    function callArg() external pure returns (uint256 r) {
        for (uint256 i = 0; i < 3; i++) r += idf(i) + idf(~i);
    }
    function whileForm() external pure returns (uint256 r) {
        uint256 i = 0;
        while (i < 3) { unchecked { r += i - 1; } r ^= ~i; i++; }
    }
    function whileStep2() external pure returns (uint256 r) {
        uint256 i;
        while (i < 7) { r = r * 10 + i; i += 3; }
    }
    function contStep() external pure returns (uint256 r) {
        for (uint256 i = 0; i < 6; i++) { if (i % 2 == 0) continue; r = r * 10 + i; }
    }
    function andOrXor() external pure returns (uint256 r) {
        for (uint256 i = 1; i < 4; i++) r = (r | (i << 200)) ^ (i & 3) ^ (type(uint256).max ^ i);
    }
    function incOther() external pure returns (uint256 r) {
        for (uint256 i = 0; i < 3; i++) { uint256 k = i; k += type(uint256).max - 2; r ^= k; if (i == 1) break; }
    }
    function structMember() external pure returns (uint256 r) {
        S memory s;
        for (uint256 i = 0; i < 3; i++) { s.a = i; s.b = uint128(i); r += s.a + s.b; }
    }
    struct S { uint256 a; uint128 b; }
    function innerBound() external pure returns (uint256 r) {
        for (uint256 i = 0; i < 4; i++) for (uint256 j = i; j < 4; j++) r += j - i;
    }
}
