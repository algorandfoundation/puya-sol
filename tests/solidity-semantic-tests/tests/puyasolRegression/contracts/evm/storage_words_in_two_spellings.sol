// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// One storage word reached in two spellings (a variable and a storage pointer, a member and its packed neighbour, a
// key and its alias), with calls, copies and exits between the accesses.
contract StorageWordsInTwoSpellings {
    struct S { uint128 a; uint128 b; uint256 c; }
    uint256 x;                                  // slot 0
    S s1;                                       // slots 1, 2
    S s2;                                       // slots 3, 4
    mapping(uint256 => uint256) m;              // slot 5
    mapping(uint256 => S) ms;                   // slot 6
    uint256[] arr;                              // slot 7
    uint256[4] fixedArr;                        // slots 8..11
    mapping(string => uint256) byName;          // slot 12
    mapping(uint256 => mapping(uint256 => uint256)) mm; // slot 13
    uint128 lo; uint128 hi;                     // slot 14

    function mapAliasWR(uint256 a, uint256 b) external returns (uint256) { m[a] = 1; m[b] = 2; return m[a]; }
    function mapAliasRWR(uint256 a, uint256 b) external returns (uint256, uint256) { m[a] = 5; uint256 t = m[a]; m[b] = 9; return (t, m[a]); }
    function mapAliasInc(uint256 a, uint256 b) external returns (uint256) { m[a] = 10; m[a] += 1; m[b] += 1; m[a] += 1; return m[b]; }
    function mapDeadWrite(uint256 a, uint256 b) external returns (uint256, uint256) { m[a] = 1; uint256 t = m[b]; m[a] = 2; return (t, m[a]); }
    function mapWWW(uint256 a, uint256 b) external returns (uint256, uint256) { m[a] = 1; m[b] = 2; m[a] = 3; m[b] = 4; return (m[a], m[b]); }

    function ptrDeclared(bool pick) external returns (uint256, uint256) {
        S storage p = pick ? s1 : s2;
        s1.a = 1; s1.b = 2;
        p.a = 7;
        return (s1.a, s1.b);
    }
    function ptrDeclared2(bool pick) external returns (uint256) {
        S storage p = pick ? s1 : s2;
        p.c = 3;
        s1.c = 4;
        return p.c;
    }
    function ptrDeadWrite(bool pick) external returns (uint256, uint256) {
        S storage p = pick ? s1 : s2;
        s1.c = 1; uint256 t = p.c; s1.c = 2; return (t, s1.c);
    }
    function ptrDirect() external returns (uint256, uint256, uint256) {
        S storage p = s1;
        s1.c = 1; p.c = 2; uint256 t = s1.c; s1.c = 3; return (t, p.c, s1.c);
    }
    function ptrMapping(uint256 k) external returns (uint256, uint256) {
        S storage p = ms[k];
        ms[k].a = 1;
        p.a = 2;
        uint256 t = ms[k].a;
        ms[k].b = 5;
        return (t, p.b);
    }
    function ptrReassign(uint256 k, uint256 j) external returns (uint256, uint256) {
        S storage p = ms[k];
        p.c = 1;
        p = ms[j];
        p.c = 2;
        return (ms[k].c, ms[j].c);
    }
    function ptrTwo(uint256 k, uint256 j) external returns (uint256, uint256) {
        S storage p = ms[k];
        S storage q = ms[j];
        p.c = 1; q.c = 2; uint256 t = p.c; q.c = 3; return (t, p.c);
    }

    function bump() internal { x += 1; }
    function readX() internal view returns (uint256) { return x; }
    function callBetween() external returns (uint256, uint256) { x = 1; uint256 t = x; bump(); return (t, x); }
    function callDead() external returns (uint256) { x = 1; bump(); x = x + 10; return x; }
    function callReadsPending() external returns (uint256) { x = 5; uint256 t = readX(); x = 6; return t; }
    function inc() internal returns (uint256) { x += 5; return 1; }
    function compound() external returns (uint256) { x = 1; x += inc(); return x; }
    function inExpr() external returns (uint256) { x = 1; uint256 t = x + inc() + x; return t; }

    function asmAlias(uint256 slot) external returns (uint256, uint256) {
        x = 1;
        assembly { sstore(slot, 2) }
        uint256 t = x;
        uint256 u;
        assembly { u := sload(slot) }
        x = 3;
        uint256 v;
        assembly { v := sload(slot) }
        return (t, u + v * 10);
    }
    function asmAliasDead(uint256 slot) external returns (uint256) {
        x = 1; uint256 t; assembly { t := sload(slot) } x = 2; return t;
    }
    function asmPacked(uint256 slot) external returns (uint256, uint256) {
        lo = 1; hi = 2;
        assembly { sstore(slot, 0) }
        return (lo, hi);
    }
    function asmStruct(uint256 slot) external returns (uint256, uint256) {
        s1.c = 1;
        S storage p;
        assembly { p.slot := slot }
        p.c = 2;
        uint256 t = s1.c;
        s1.c = 3;
        return (t, p.c);
    }

    function fill() internal { while (arr.length < 8) arr.push(0); }
    function arrAlias(uint256 i, uint256 j) external returns (uint256) { fill(); arr[i] = 1; arr[j + 1] = 2; return arr[i]; }
    function arrIdxMove(uint256 i) external returns (uint256, uint256) { fill(); arr[i] = 1; i++; arr[i] = 2; i--; return (arr[i], arr[i + 1]); }
    function arrPushPop() external returns (uint256, uint256, uint256) {
        fill();
        uint256 n = arr.length; arr.push(41); arr.push(42); uint256 a = arr[arr.length - 1]; arr.pop();
        uint256 d = arr.length - n; uint256 b = arr[arr.length - 1]; arr.pop();
        return (d, a, b);
    }
    function arrLen() external returns (uint256, uint256) {
        fill();
        uint256 n = arr.length; arr.push(1); uint256 k = arr.length; arr.pop(); return (k - n, arr.length - n);
    }
    function fixedAlias(uint256 i, uint256 j) external returns (uint256, uint256) {
        fixedArr[i] = 1; fixedArr[j] = 2; uint256 t = fixedArr[i]; fixedArr[1] = 9; return (t, fixedArr[j]);
    }
    function fixedCopy() external returns (uint256, uint256) {
        fixedArr[1] = 5; uint256[4] memory t = fixedArr; fixedArr[1] = 6; uint256[4] memory u = fixedArr; return (t[1], u[1]);
    }
    function fixedDelete() external returns (uint256, uint256) {
        fixedArr[2] = 5; uint256 t = fixedArr[2]; delete fixedArr; return (t, fixedArr[2]);
    }

    function strKey() external returns (uint256, uint256) {
        string memory k = "ab";
        byName[k] = 1;
        bytes(k)[0] = "x";
        byName[k] = 2;
        return (byName["ab"], byName["xb"]);
    }
    function strKeyAsm() external returns (uint256, uint256) {
        string memory k = "cd";
        byName[k] = 1;
        assembly { mstore8(add(k, 0x20), 0x78) }
        uint256 t = byName[k];
        byName[k] = 3;
        return (t, byName["cd"]);
    }

    function nested(uint256 a, uint256 b) external returns (uint256) { mm[a][b] = 1; mm[b][a] = 2; return mm[a][b]; }
    function viaStored(uint256 k) external returns (uint256) { x = k; m[x] = 1; x = k + 1; m[x] = 2; return m[k]; }
    function delBetween(uint256 k) external returns (uint256, uint256) { ms[k].c = 5; uint256 t = ms[k].c; delete ms[k]; return (t, ms[k].c); }
    function swap() external returns (uint256, uint256) { s1.c = 1; s2.c = 2; (s1.c, s2.c) = (s2.c, s1.c); return (s1.c, s2.c); }
    function structCopy() external returns (uint256, uint256) { s1.c = 1; s2.c = 9; s1 = s2; uint256 t = s1.c; s2.c = 4; return (t, s1.c); }
    function structMem() external returns (uint256, uint256) { s1.a = 1; s1.b = 2; S memory t = s1; s1.a = 3; return (t.a, s1.a); }
    function evalOrder(uint256 i) external returns (uint256, uint256, uint256) { m[i] = 0; m[i + 1] = 0; m[i] = (i = i + 1); return (i, m[i], m[i - 1]); }
    function evalOrder2(uint256 i) external returns (uint256, uint256, uint256) { fill(); arr[i] = 0; arr[i + 1] = 0; arr[i] = i++; return (i, arr[i], arr[i - 1]); }

    function setX(uint256 v) external { x = v; }
    function getX() external view returns (uint256) { return x; }
    function selfCall() external returns (uint256, uint256) { x = 1; uint256 t = x; this.setX(9); return (t, x); }
    function earlyStop(bool halt) external returns (uint256) { x = 77; if (halt) { assembly { stop() } } x = 78; return x; }
    function straightStop() external { x = 55; assembly { return(0, 0) } }
    function packed() external returns (uint256, uint256) { lo = 1; hi = 2; lo += hi; hi += lo; return (lo, hi); }
}
