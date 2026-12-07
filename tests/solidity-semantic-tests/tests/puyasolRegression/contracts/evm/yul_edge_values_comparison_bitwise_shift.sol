// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// Yul lt, gt, slt, sgt, eq, and, or, xor, shl, shr and sar over a cross product of edge values. h<...>() chains a
// keccak256 over every result; d_<op>(a, b, c) runs one.
contract YulEdgeValuesComparisonBitwiseShift {
    function d_lt(uint256 a, uint256 b, uint256 c) external pure returns (uint256 r) { assembly { r := lt(a, b) } }
    function h_lt() external pure returns (bytes32 h) {
        uint256[8] memory A = [uint256(0x0), 0x1, 0x7, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xfffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffe, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        uint256[8] memory B = [uint256(0x0), 0x1, 0x7, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xfffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffe, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        for (uint256 i = 0; i < 8; i++) for (uint256 j = 0; j < 8; j++) {
            uint256 a = A[i]; uint256 b; uint256 c; b; c; b = B[j]; uint256 r;
            assembly { r := lt(a, b) mstore(0, h) mstore(0x20, r) h := keccak256(0, 0x40) }
        }
    }
    function d_gt(uint256 a, uint256 b, uint256 c) external pure returns (uint256 r) { assembly { r := gt(a, b) } }
    function h_gt() external pure returns (bytes32 h) {
        uint256[8] memory A = [uint256(0x0), 0x1, 0x7, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xfffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffe, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        uint256[8] memory B = [uint256(0x0), 0x1, 0x7, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xfffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffe, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        for (uint256 i = 0; i < 8; i++) for (uint256 j = 0; j < 8; j++) {
            uint256 a = A[i]; uint256 b; uint256 c; b; c; b = B[j]; uint256 r;
            assembly { r := gt(a, b) mstore(0, h) mstore(0x20, r) h := keccak256(0, 0x40) }
        }
    }
    function d_slt(uint256 a, uint256 b, uint256 c) external pure returns (uint256 r) { assembly { r := slt(a, b) } }
    function h_slt() external pure returns (bytes32 h) {
        uint256[8] memory A = [uint256(0x0), 0x1, 0x7, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xfffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffe, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        uint256[8] memory B = [uint256(0x0), 0x1, 0x7, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xfffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffe, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        for (uint256 i = 0; i < 8; i++) for (uint256 j = 0; j < 8; j++) {
            uint256 a = A[i]; uint256 b; uint256 c; b; c; b = B[j]; uint256 r;
            assembly { r := slt(a, b) mstore(0, h) mstore(0x20, r) h := keccak256(0, 0x40) }
        }
    }
    function d_sgt(uint256 a, uint256 b, uint256 c) external pure returns (uint256 r) { assembly { r := sgt(a, b) } }
    function h_sgt() external pure returns (bytes32 h) {
        uint256[8] memory A = [uint256(0x0), 0x1, 0x7, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xfffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffe, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        uint256[8] memory B = [uint256(0x0), 0x1, 0x7, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xfffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffe, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        for (uint256 i = 0; i < 8; i++) for (uint256 j = 0; j < 8; j++) {
            uint256 a = A[i]; uint256 b; uint256 c; b; c; b = B[j]; uint256 r;
            assembly { r := sgt(a, b) mstore(0, h) mstore(0x20, r) h := keccak256(0, 0x40) }
        }
    }
    function d_eq(uint256 a, uint256 b, uint256 c) external pure returns (uint256 r) { assembly { r := eq(a, b) } }
    function h_eq() external pure returns (bytes32 h) {
        uint256[8] memory A = [uint256(0x0), 0x1, 0x7, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xfffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffe, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        uint256[8] memory B = [uint256(0x0), 0x1, 0x7, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xfffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffe, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        for (uint256 i = 0; i < 8; i++) for (uint256 j = 0; j < 8; j++) {
            uint256 a = A[i]; uint256 b; uint256 c; b; c; b = B[j]; uint256 r;
            assembly { r := eq(a, b) mstore(0, h) mstore(0x20, r) h := keccak256(0, 0x40) }
        }
    }
    function d_and(uint256 a, uint256 b, uint256 c) external pure returns (uint256 r) { assembly { r := and(a, b) } }
    function h_and() external pure returns (bytes32 h) {
        uint256[8] memory A = [uint256(0x0), 0x1, 0x7, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xfffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffe, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        uint256[8] memory B = [uint256(0x0), 0x1, 0x7, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xfffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffe, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        for (uint256 i = 0; i < 8; i++) for (uint256 j = 0; j < 8; j++) {
            uint256 a = A[i]; uint256 b; uint256 c; b; c; b = B[j]; uint256 r;
            assembly { r := and(a, b) mstore(0, h) mstore(0x20, r) h := keccak256(0, 0x40) }
        }
    }
    function d_or(uint256 a, uint256 b, uint256 c) external pure returns (uint256 r) { assembly { r := or(a, b) } }
    function h_or() external pure returns (bytes32 h) {
        uint256[8] memory A = [uint256(0x0), 0x1, 0x7, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xfffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffe, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        uint256[8] memory B = [uint256(0x0), 0x1, 0x7, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xfffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffe, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        for (uint256 i = 0; i < 8; i++) for (uint256 j = 0; j < 8; j++) {
            uint256 a = A[i]; uint256 b; uint256 c; b; c; b = B[j]; uint256 r;
            assembly { r := or(a, b) mstore(0, h) mstore(0x20, r) h := keccak256(0, 0x40) }
        }
    }
    function d_xor(uint256 a, uint256 b, uint256 c) external pure returns (uint256 r) { assembly { r := xor(a, b) } }
    function h_xor() external pure returns (bytes32 h) {
        uint256[8] memory A = [uint256(0x0), 0x1, 0x7, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xfffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffe, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        uint256[8] memory B = [uint256(0x0), 0x1, 0x7, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xfffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffe, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        for (uint256 i = 0; i < 8; i++) for (uint256 j = 0; j < 8; j++) {
            uint256 a = A[i]; uint256 b; uint256 c; b; c; b = B[j]; uint256 r;
            assembly { r := xor(a, b) mstore(0, h) mstore(0x20, r) h := keccak256(0, 0x40) }
        }
    }
    function d_shl(uint256 a, uint256 b, uint256 c) external pure returns (uint256 r) { assembly { r := shl(a, b) } }
    function h_shl() external pure returns (bytes32 h) {
        uint256[11] memory A = [uint256(0x0), 0x1, 0x8, 0x1e, 0x1f, 0x20, 0xff, 0x100, 0x101, 0x10000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        uint256[8] memory B = [uint256(0x0), 0x1, 0x7, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xfffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffe, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        for (uint256 i = 0; i < 11; i++) for (uint256 j = 0; j < 8; j++) {
            uint256 a = A[i]; uint256 b; uint256 c; b; c; b = B[j]; uint256 r;
            assembly { r := shl(a, b) mstore(0, h) mstore(0x20, r) h := keccak256(0, 0x40) }
        }
    }
    function d_shr(uint256 a, uint256 b, uint256 c) external pure returns (uint256 r) { assembly { r := shr(a, b) } }
    function h_shr() external pure returns (bytes32 h) {
        uint256[11] memory A = [uint256(0x0), 0x1, 0x8, 0x1e, 0x1f, 0x20, 0xff, 0x100, 0x101, 0x10000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        uint256[8] memory B = [uint256(0x0), 0x1, 0x7, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xfffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffe, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        for (uint256 i = 0; i < 11; i++) for (uint256 j = 0; j < 8; j++) {
            uint256 a = A[i]; uint256 b; uint256 c; b; c; b = B[j]; uint256 r;
            assembly { r := shr(a, b) mstore(0, h) mstore(0x20, r) h := keccak256(0, 0x40) }
        }
    }
    function d_sar(uint256 a, uint256 b, uint256 c) external pure returns (uint256 r) { assembly { r := sar(a, b) } }
    function h_sar() external pure returns (bytes32 h) {
        uint256[11] memory A = [uint256(0x0), 0x1, 0x8, 0x1e, 0x1f, 0x20, 0xff, 0x100, 0x101, 0x10000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        uint256[8] memory B = [uint256(0x0), 0x1, 0x7, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xfffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffe, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        for (uint256 i = 0; i < 11; i++) for (uint256 j = 0; j < 8; j++) {
            uint256 a = A[i]; uint256 b; uint256 c; b; c; b = B[j]; uint256 r;
            assembly { r := sar(a, b) mstore(0, h) mstore(0x20, r) h := keccak256(0, 0x40) }
        }
    }
}
