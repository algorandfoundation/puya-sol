// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// The slot of an assignment target is evaluated once: the index variable changes before the store, in array elements,
// mapping entries and struct members, and an index that wraps onto slot 0.
contract StorageTargetSlotEvaluatedOnce {
    struct S { uint256 a; uint256 b; }
    uint256[] arr;                     // slot 0
    mapping(uint256 => uint256) m;     // slot 1
    mapping(uint256 => S) ms;          // slot 2
    uint256 x;                         // slot 3

    function fill() internal { while (arr.length < 8) arr.push(0); for (uint256 k = 0; k < 8; k++) arr[k] = 100 + k; }

    function tupleIdx(uint256 i) external returns (uint256, uint256, uint256) { fill(); (arr[i], i) = (7, 5); return (arr[i], arr[0], i); }
    function tupleIdx2(uint256 i) external returns (uint256, uint256, uint256) { fill(); (i, arr[i]) = (5, 7); return (arr[i], arr[0], i); }
    function tupleMap(uint256 k) external returns (uint256, uint256) { m[k] = 1; m[k + 1] = 2; (m[k], k) = (9, k + 1); return (m[k], m[k - 1]); }
    function compoundIdx(uint256 i) external returns (uint256, uint256, uint256) { fill(); arr[i] += (i = i + 1); return (i, arr[i - 1], arr[i]); }
    function compoundIdx2(uint256 i) external returns (uint256, uint256, uint256) { fill(); arr[i += 1] += (i = i + 2); return (i, arr[1], arr[3]); }
    function incIdx(uint256 i) external returns (uint256, uint256, uint256) { fill(); arr[i++] += 10; return (i, arr[i - 1], arr[i]); }
    function incIdx2(uint256 i) external returns (uint256, uint256) { fill(); uint256 t = arr[i++] + arr[i++] * 1000; arr[i--] = 1; arr[i--] = 2; return (t, arr[1] + arr[2] * 1000); }
    function mapInc(uint256 k) external returns (uint256, uint256) { m[k] = 1; m[k + 1] = 2; m[k++] += 10; uint256 t = m[k]; m[k--] += 100; return (t, m[k] + m[k + 1] * 1000); }
    function postPre(uint256 i) external returns (uint256, uint256, uint256) { fill(); uint256 t = arr[i]++ + (i = i + 1) + arr[i]; return (t, arr[i - 1], arr[i]); }
    function nestedAssign(uint256 i) external returns (uint256, uint256, uint256) { fill(); arr[i] = arr[i = i + 1] = 9; return (i, arr[i - 1], arr[i]); }
    function structIdx(uint256 k) external returns (uint256, uint256, uint256) {
        ms[k].a = 1; ms[k + 1].a = 2;
        S storage p = ms[k];
        k = k + 1;
        p.a = 5; ms[k].a = 6;
        uint256 t = p.a;
        p.b = ms[k].a;
        return (t, ms[k - 1].b, ms[k].a);
    }
    function deleteIdx(uint256 i) external returns (uint256, uint256, uint256) { fill(); delete arr[i++]; return (i, arr[i - 1], arr[i]); }
    function callIdx(uint256 i) external returns (uint256, uint256) { fill(); arr[i] = next(i); return (arr[i], x); }
    function next(uint256 i) internal returns (uint256) { x = arr[i] + 1; arr[i] = 0; return x; }
    function condIdx(uint256 i, bool c) external returns (uint256, uint256) { fill(); arr[c ? i : i + 1] = 1; i = c ? i + 1 : i; return (arr[i], arr[c ? i - 1 : i + 1]); }
    function loopIdx() external returns (uint256 s) {
        fill();
        for (uint256 i = 0; i < 7; i++) { arr[i] = arr[i + 1]; arr[i + 1] = arr[i] + 1; s += arr[i]; }
    }
    function whileIdx() external returns (uint256 s) {
        fill();
        uint256 i = 0;
        while (i < 6) { uint256 t = arr[i]; i += 2; arr[i] += t; s += arr[i] + arr[i - 2]; }
    }
}
