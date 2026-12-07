// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// Statements: locals declared in a loop body are zero on every iteration, shadowing, do-while with continue and break,
// for with a side-effecting post expression, loops with missing parts, side effects in conditions, returns from nested
// loops, unchecked scopes around internal calls, tuple declarations with gaps, discarded expressions that revert,
// default function pointers, delete of locals.
contract StatementFormsAndScopes {
    uint256 public x;
    struct S { uint256 a; uint128 b; }
    enum E { A, B, C }
    S[] public sarr;
    function t(uint256 v) internal returns (uint256) { x = x * 10 + v; return v; }
    function three() internal pure returns (uint256, bool, bytes memory) { return (7, true, hex"0102"); }
    function sub1(uint256 a) internal pure returns (uint256) { return a - 1; }

    function loopDefault() external pure returns (uint256 r) {
        for (uint256 i = 0; i < 3; i++) { uint256 y; r = r * 10 + y; y = i + 5; r += y; }
    }
    function loopDefaultTypes() external pure returns (uint256 r) {
        for (uint256 i = 0; i < 2; i++) {
            S memory s; uint256[2] memory a; bytes memory b; string memory str;
            r = r * 2 + s.a + s.b + a[0] + a[1] + b.length + bytes(str).length;
            s.a = 1; s.b = 2; a[0] = 3; a[1] = 4; b = hex"aabb"; str = "xyz";
        }
        for (uint256 i = 0; i < 2; i++) {
            bool f; address ad; E e; int8 n; bytes32 h; uint256[] memory d;
            r = r * 2 + (f ? 1 : 0) + (ad == address(0) ? 0 : 1) + uint8(e) + uint8(n) + uint256(h) + d.length;
            f = true; ad = address(5); e = E.C; n = -1; h = bytes32(uint256(9)); d = new uint256[](3);
        }
    }
    function whileDefault() external pure returns (uint256 r) {
        uint256 i;
        while (i < 3) { uint256 y; S memory s; r = r * 10 + y + s.a; y = 4; s.a = 5; i++; }
    }
    function shadow() external pure returns (uint256 r) {
        uint256 a = 1;
        { uint256 a = 2; r = r * 10 + a; { uint256 a = 3; r = r * 10 + a; } r = r * 10 + a; }
        r = r * 10 + a;
        for (uint256 a = 7; a < 8; a++) r = r * 10 + a;
        r = r * 10 + a;
    }
    function doWhileCont() external pure returns (uint256 r, uint256 n) {
        uint256 i = 0;
        do { i++; if (i % 2 == 0) continue; r += i; } while (i < 5);
        n = i;
    }
    function doWhileCondEffect() external returns (uint256 r) {
        x = 0; uint256 i;
        do { i++; if (i == 2) continue; r += i; } while (t(i) < 3);
        r = r * 1000 + x;
    }
    function doWhileOnce() external pure returns (uint256 r) { do { r++; } while (false); }
    function doWhileBreak() external returns (uint256 r) {
        x = 0; uint256 i;
        do { i++; if (i == 3) break; unchecked { if (i == 1) continue; } r += 10; } while (t(1) > 0);
        r = r * 1000 + x;
    }
    function forPostEffect() external returns (uint256 r) {
        x = 0;
        for (uint256 i = 0; i < 7; i += t(2)) { if (i == 2) continue; r += i; }
        r = r * 10000 + x;
    }
    function forNoParts() external pure returns (uint256 r) {
        uint256 i;
        for (;;) { if (++i > 3) break; }
        for (uint256 j = 0; ; j++) { if (j == 3) break; r += j; }
        for (; i < 9; ) { i += 2; }
        r = r * 100 + i;
    }
    function condEffects() external returns (uint256 r) {
        x = 0; uint256 i;
        while (t(1) + i < 4) { i++; if (i == 2) continue; r += i; }
        if (t(2) == 3) r += 100; else if (t(3) == 3) r += 200; else r += 300;
        r = r * 100000 + x;
    }
    function nested() external pure returns (uint256 r) {
        for (uint256 i = 0; i < 4; i++) {
            for (uint256 j = 0; j < 4; j++) { if (j == 2) continue; if (j == 3) break; r += i * 10 + j; }
            if (i == 2) break;
            uint256 k = 0;
            while (true) { k++; if (k > i) break; r += 1000; }
        }
    }
    function retInLoops(uint256 n) external pure returns (uint256) {
        unchecked {
            for (uint256 i = 0; i < 5; i++) { for (uint256 j = 0; j < 5; j++) { if (i * j == n) return i - 5 + j; } }
        }
        return 999;
    }
    function uncheckedScope(uint256 a) external pure returns (uint256 r) {
        unchecked { r = a - 1; { r = r - 1; } }
        r = r + 3;
        unchecked { r = sub1(a + 1) - 1; }
    }
    function uncheckedCallChecked(uint256 a) external pure returns (uint256 r) { unchecked { r = sub1(a); } }
    function checkedAfterUnchecked(uint256 a) external pure returns (uint256 r) { unchecked { r = a - 1; } r = a - 1; }
    function tupleDecl() external pure returns (uint256 r, uint256 l) {
        (uint256 a, , bytes memory c) = three();
        (uint8 d, int16 e) = (uint8(1), int16(-2));
        (uint256 f, int256 g) = (d, e);
        (, bool h, ) = three();
        r = a * 1000 + d * 100 + f * 10 + (h ? 1 : 0); l = uint256(g) + c.length;
    }
    function discardRevert(uint256 a, uint256 b) external pure returns (uint256) { a / b; return 1; }
    function discardSub(uint256 a, uint256 b) external pure returns (uint256) { a - b; return 1; }
    function discardIndex(uint256 i) external pure returns (uint256) { uint256[3] memory arr; arr[i]; return 1; }
    function discardCond(bool c) external returns (uint256) { x = 0; c ? t(1) : t(2); (t(3), t(4)); return x; }
    function assignInCond(uint256 a) external returns (uint256 r) {
        x = 0; uint256 y;
        if ((y = t(a)) > 2) r = y; else r = y + 100;
        while ((y = y + 1) < 6) r += y;
        r = r * 100 + x;
    }
    function fnPtrDefault(bool call) external pure returns (uint256) {
        function(uint256) internal pure returns (uint256) p;
        if (call) return p(1);
        return 5;
    }
    function condTuple(bool c) external pure returns (uint256, uint256) { return c ? (uint256(1), uint256(2)) : (uint256(3), uint256(4)); }
    function memAliasLoop() external pure returns (uint256 r) {
        S[] memory arr = new S[](3);
        for (uint256 i = 0; i < 3; i++) { S memory s = S(i, 1); arr[i] = s; s.a = 90 + i; }
        r = arr[0].a * 10000 + arr[1].a * 100 + arr[2].a;
    }
    function storagePtrLoop() external returns (uint256 r) {
        for (uint256 i = 0; i < 3; i++) sarr.push(S(i, 0));
        for (uint256 i = 0; i < sarr.length; i++) { S storage p = sarr[i]; p.b = uint128(p.a * 2 + 1); }
        for (uint256 i = 0; i < 3; i++) r = r * 10 + sarr[i].b;
        delete sarr;
    }
    function wrap8() external pure returns (uint256 n) { unchecked { for (uint8 i = 250; i != 5; i++) n++; } }
    function deleteLocal() external pure returns (uint256 r) { uint256 y = 5; S memory s = S(1, 2); delete y; delete s; r = y + s.a + s.b; }
    function earlyRet(uint256 a) external pure returns (uint256 r) { r = 5; if (a > 3) { return 9; } r = 6; }
    function namedRetDefault(bool c) external pure returns (uint256 r, bool f, bytes memory b) { if (c) { r = 1; f = true; b = hex"ff"; } }
}
