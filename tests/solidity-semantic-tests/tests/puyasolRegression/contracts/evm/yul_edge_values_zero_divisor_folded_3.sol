// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// Yul division and modulo by zero, by one and by -1, operands held in Yul variables, and operands that fold to a
// constant over a cross product of edge values. h<...>() chains a keccak256 over every result; the expression is the
// comment above each function.
contract YulEdgeValuesZeroDivisorFolded3 {
    // add(slt(not(0), 0), a)
    function h0() external returns (bytes32 h) {
        uint256[8] memory A = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        uint256[8] memory B = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        for (uint256 i = 0; i < 8; i++) for (uint256 j = 0; j < 8; j++) {
            uint256 a = A[i]; uint256 b = B[j]; uint256 r;
            assembly {  r := add(slt(not(0), 0), a) mstore(0, h) mstore(0x20, r) h := keccak256(0, 0x40) }
        }
    }
    // add(sgt(0, not(0)), a)
    function h1() external returns (bytes32 h) {
        uint256[8] memory A = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        uint256[8] memory B = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        for (uint256 i = 0; i < 8; i++) for (uint256 j = 0; j < 8; j++) {
            uint256 a = A[i]; uint256 b = B[j]; uint256 r;
            assembly {  r := add(sgt(0, not(0)), a) mstore(0, h) mstore(0x20, r) h := keccak256(0, 0x40) }
        }
    }
    // add(shl(256, 1), a)
    function h2() external returns (bytes32 h) {
        uint256[8] memory A = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        uint256[8] memory B = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        for (uint256 i = 0; i < 8; i++) for (uint256 j = 0; j < 8; j++) {
            uint256 a = A[i]; uint256 b = B[j]; uint256 r;
            assembly {  r := add(shl(256, 1), a) mstore(0, h) mstore(0x20, r) h := keccak256(0, 0x40) }
        }
    }
    // add(shr(256, not(0)), a)
    function h3() external returns (bytes32 h) {
        uint256[8] memory A = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        uint256[8] memory B = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        for (uint256 i = 0; i < 8; i++) for (uint256 j = 0; j < 8; j++) {
            uint256 a = A[i]; uint256 b = B[j]; uint256 r;
            assembly {  r := add(shr(256, not(0)), a) mstore(0, h) mstore(0x20, r) h := keccak256(0, 0x40) }
        }
    }
    // add(iszero(iszero(5)), a)
    function h4() external returns (bytes32 h) {
        uint256[8] memory A = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        uint256[8] memory B = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        for (uint256 i = 0; i < 8; i++) for (uint256 j = 0; j < 8; j++) {
            uint256 a = A[i]; uint256 b = B[j]; uint256 r;
            assembly {  r := add(iszero(iszero(5)), a) mstore(0, h) mstore(0x20, r) h := keccak256(0, 0x40) }
        }
    }
    // add(smod(sub(0, 7), 3), a)
    function h5() external returns (bytes32 h) {
        uint256[8] memory A = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        uint256[8] memory B = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        for (uint256 i = 0; i < 8; i++) for (uint256 j = 0; j < 8; j++) {
            uint256 a = A[i]; uint256 b = B[j]; uint256 r;
            assembly {  r := add(smod(sub(0, 7), 3), a) mstore(0, h) mstore(0x20, r) h := keccak256(0, 0x40) }
        }
    }
    // add(sdiv(sub(0, 7), 2), a)
    function h6() external returns (bytes32 h) {
        uint256[8] memory A = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        uint256[8] memory B = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        for (uint256 i = 0; i < 8; i++) for (uint256 j = 0; j < 8; j++) {
            uint256 a = A[i]; uint256 b = B[j]; uint256 r;
            assembly {  r := add(sdiv(sub(0, 7), 2), a) mstore(0, h) mstore(0x20, r) h := keccak256(0, 0x40) }
        }
    }
    // add(signextend(1, 0x8000), a)
    function h7() external returns (bytes32 h) {
        uint256[8] memory A = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        uint256[8] memory B = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        for (uint256 i = 0; i < 8; i++) for (uint256 j = 0; j < 8; j++) {
            uint256 a = A[i]; uint256 b = B[j]; uint256 r;
            assembly {  r := add(signextend(1, 0x8000), a) mstore(0, h) mstore(0x20, r) h := keccak256(0, 0x40) }
        }
    }
    // add(byte(31, 0x1234), a)
    function h8() external returns (bytes32 h) {
        uint256[8] memory A = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        uint256[8] memory B = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        for (uint256 i = 0; i < 8; i++) for (uint256 j = 0; j < 8; j++) {
            uint256 a = A[i]; uint256 b = B[j]; uint256 r;
            assembly {  r := add(byte(31, 0x1234), a) mstore(0, h) mstore(0x20, r) h := keccak256(0, 0x40) }
        }
    }
    // add(mod(not(0), 10), a)
    function h9() external returns (bytes32 h) {
        uint256[8] memory A = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        uint256[8] memory B = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        for (uint256 i = 0; i < 8; i++) for (uint256 j = 0; j < 8; j++) {
            uint256 a = A[i]; uint256 b = B[j]; uint256 r;
            assembly {  r := add(mod(not(0), 10), a) mstore(0, h) mstore(0x20, r) h := keccak256(0, 0x40) }
        }
    }
    // add(div(not(0), 3), a)
    function h10() external returns (bytes32 h) {
        uint256[8] memory A = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        uint256[8] memory B = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        for (uint256 i = 0; i < 8; i++) for (uint256 j = 0; j < 8; j++) {
            uint256 a = A[i]; uint256 b = B[j]; uint256 r;
            assembly {  r := add(div(not(0), 3), a) mstore(0, h) mstore(0x20, r) h := keccak256(0, 0x40) }
        }
    }
    // add(xor(not(0), 1), a)
    function h11() external returns (bytes32 h) {
        uint256[8] memory A = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        uint256[8] memory B = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        for (uint256 i = 0; i < 8; i++) for (uint256 j = 0; j < 8; j++) {
            uint256 a = A[i]; uint256 b = B[j]; uint256 r;
            assembly {  r := add(xor(not(0), 1), a) mstore(0, h) mstore(0x20, r) h := keccak256(0, 0x40) }
        }
    }
    // add(and(not(0), 0xf0f0), a)
    function h12() external returns (bytes32 h) {
        uint256[8] memory A = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        uint256[8] memory B = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        for (uint256 i = 0; i < 8; i++) for (uint256 j = 0; j < 8; j++) {
            uint256 a = A[i]; uint256 b = B[j]; uint256 r;
            assembly {  r := add(and(not(0), 0xf0f0), a) mstore(0, h) mstore(0x20, r) h := keccak256(0, 0x40) }
        }
    }
    // add(or(shl(255, 1), 1), a)
    function h13() external returns (bytes32 h) {
        uint256[8] memory A = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        uint256[8] memory B = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        for (uint256 i = 0; i < 8; i++) for (uint256 j = 0; j < 8; j++) {
            uint256 a = A[i]; uint256 b = B[j]; uint256 r;
            assembly {  r := add(or(shl(255, 1), 1), a) mstore(0, h) mstore(0x20, r) h := keccak256(0, 0x40) }
        }
    }
}
