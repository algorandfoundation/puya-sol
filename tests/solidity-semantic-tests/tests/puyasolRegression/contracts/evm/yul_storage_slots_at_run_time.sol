// SPDX-License-Identifier: MIT
pragma solidity ^0.8.24;

// sload and sstore on slots known only at run time, on slots read from memory, storage and transient storage, mixed
// with typed access to the same variables.
contract YulStorageSlotsAtRunTime {
    uint256 a0;                       // slot 0
    uint256 a1;                       // slot 1
    mapping(uint256 => uint256) m;    // slot 2
    uint256[] arr;                    // slot 3

    function yulAlias(uint256 s, uint256 t) external returns (uint256 r) {
        assembly { sstore(s, 1) sstore(t, 2) r := sload(s) }
    }
    function yulAddAlias(uint256 s) external returns (uint256 r) {
        assembly { sstore(add(s, 1), 1) let u := add(s, 1) sstore(u, 2) r := sload(add(s, 1)) }
    }
    function yulSumAlias(uint256 s, uint256 d) external returns (uint256 r) {
        assembly { sstore(add(s, d), 1) sstore(add(s, 1), 2) r := sload(add(s, d)) }
    }
    function yulReassign(uint256 s) external returns (uint256 r) {
        assembly {
            let p := s
            sstore(p, 1)
            p := add(p, 1)
            sstore(p, 2)
            p := s
            r := add(sload(p), mul(10, sload(add(p, 1))))
        }
    }
    function yulIndirect() external returns (uint256 r) {
        assembly { sstore(0, 1) sstore(sload(0), 5) sstore(0, 7) sstore(sload(0), 6) r := add(sload(1), mul(10, sload(7))) }
    }
    function yulMem(uint256 k1, uint256 k2) external returns (uint256 r) {
        assembly {
            mstore(0, k1) mstore(0x20, 2)
            let s1 := keccak256(0, 0x40)
            sstore(s1, 11)
            mstore(0, k2)
            let s2 := keccak256(0, 0x40)
            sstore(s2, 22)
            r := add(sload(s1), mul(100, sload(s2)))
        }
    }
    function yulMemLoad(uint256 s1, uint256 s2) external returns (uint256 r) {
        assembly {
            mstore(0x80, s1)
            sstore(mload(0x80), 11)
            mstore(0x80, s2)
            sstore(mload(0x80), 22)
            r := add(sload(s1), mul(100, sload(mload(0x80))))
        }
    }
    function mixMap(uint256 k) external returns (uint256 r, uint256 q) {
        m[k] = 4;
        assembly { mstore(0, k) mstore(0x20, 2) let s := keccak256(0, 0x40) r := sload(s) sstore(s, 6) }
        q = m[k];
    }
    function mixArr(uint256 i) external returns (uint256 r, uint256 q) {
        while (arr.length < 4) arr.push(0);
        arr[i] = 3;
        assembly { mstore(0, 3) let base := keccak256(0, 0x20) r := sload(add(base, i)) sstore(add(base, i), 8) }
        q = arr[i];
    }
    function mixDeclared(uint256 s) external returns (uint256 r, uint256 q) {
        a1 = 4;
        assembly { r := sload(s) sstore(s, 6) }
        q = a1;
        a1 = 9;
        assembly { r := add(r, mul(10, sload(s))) }
    }
    function transientSlot() external returns (uint256 r) {
        assembly { tstore(0, 5) sstore(tload(0), 1) tstore(0, 6) sstore(tload(0), 2) r := add(sload(5), mul(10, sload(6))) }
    }
    function cond(bool c) external returns (uint256) { a0 = 1; a1 = 2; uint256 t = c ? a0 : a1; a0 = 3; return t + (c ? a0 : a1) * 10; }
    function w() internal returns (bool) { a0 = 9; return true; }
    function shortCircuit(bool c) external returns (uint256) { a0 = 1; bool r = c && w(); return a0 + (r ? 100 : 0); }
    function condCall(bool c) external returns (uint256) { a0 = 1; uint256 t = a0 + (c ? (w() ? a0 : 0) : a0) + a0; return t; }
    function loop(uint256 n) external returns (uint256) {
        while (arr.length < 8) arr.push(0);
        arr[0] = 1;
        for (uint256 i = 1; i < n; i++) { arr[i] = arr[i - 1] + 1; arr[i] += arr[i - 1]; }
        return arr[n - 1];
    }
    function countdown() external returns (uint256 c) { a0 = 3; do { a0 -= 1; c++; } while (a0 > 0); }
    function leave_(uint256 s) external returns (uint256 r) {
        assembly {
            function put(slot, v) { sstore(slot, v) }
            sstore(s, 1)
            put(s, 2)
            r := sload(s)
            sstore(s, 3)
            put(add(s, 0), 4)
            r := add(r, mul(10, sload(s)))
        }
    }
    function wrap() external returns (uint256 r, uint256 q) {
        assembly { sstore(3, not(0)) }
        uint256 base = uint256(keccak256(abi.encode(uint256(3))));
        uint256 idx;
        unchecked { idx = 0 - base; }
        a0 = 1;
        arr[idx] = 7;
        r = a0;
        a0 = 2;
        q = arr[idx];
        assembly { sstore(3, 4) }
    }
}
