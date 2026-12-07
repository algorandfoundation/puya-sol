// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// Yul shifts, signextend, byte and exp with one constant operand (at, below and past the word width) over a cross
// product of edge values. h<...>() chains a keccak256 over every result; the expression is the comment above each
// function.
contract YulEdgeValuesConstantOperand1 {
    // shl(0, a)
    function h0() external returns (bytes32 h) {
        uint256[8] memory A = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        uint256[8] memory B = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        for (uint256 i = 0; i < 8; i++) for (uint256 j = 0; j < 8; j++) {
            uint256 a = A[i]; uint256 b = B[j]; uint256 r;
            assembly {  r := shl(0, a) mstore(0, h) mstore(0x20, r) h := keccak256(0, 0x40) }
        }
    }
    // shl(1, a)
    function h1() external returns (bytes32 h) {
        uint256[8] memory A = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        uint256[8] memory B = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        for (uint256 i = 0; i < 8; i++) for (uint256 j = 0; j < 8; j++) {
            uint256 a = A[i]; uint256 b = B[j]; uint256 r;
            assembly {  r := shl(1, a) mstore(0, h) mstore(0x20, r) h := keccak256(0, 0x40) }
        }
    }
    // shl(8, a)
    function h2() external returns (bytes32 h) {
        uint256[8] memory A = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        uint256[8] memory B = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        for (uint256 i = 0; i < 8; i++) for (uint256 j = 0; j < 8; j++) {
            uint256 a = A[i]; uint256 b = B[j]; uint256 r;
            assembly {  r := shl(8, a) mstore(0, h) mstore(0x20, r) h := keccak256(0, 0x40) }
        }
    }
    // shl(255, a)
    function h3() external returns (bytes32 h) {
        uint256[8] memory A = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        uint256[8] memory B = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        for (uint256 i = 0; i < 8; i++) for (uint256 j = 0; j < 8; j++) {
            uint256 a = A[i]; uint256 b = B[j]; uint256 r;
            assembly {  r := shl(255, a) mstore(0, h) mstore(0x20, r) h := keccak256(0, 0x40) }
        }
    }
    // shl(256, a)
    function h4() external returns (bytes32 h) {
        uint256[8] memory A = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        uint256[8] memory B = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        for (uint256 i = 0; i < 8; i++) for (uint256 j = 0; j < 8; j++) {
            uint256 a = A[i]; uint256 b = B[j]; uint256 r;
            assembly {  r := shl(256, a) mstore(0, h) mstore(0x20, r) h := keccak256(0, 0x40) }
        }
    }
    // shl(257, a)
    function h5() external returns (bytes32 h) {
        uint256[8] memory A = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        uint256[8] memory B = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        for (uint256 i = 0; i < 8; i++) for (uint256 j = 0; j < 8; j++) {
            uint256 a = A[i]; uint256 b = B[j]; uint256 r;
            assembly {  r := shl(257, a) mstore(0, h) mstore(0x20, r) h := keccak256(0, 0x40) }
        }
    }
    // shl(0x10000000000000000, a)
    function h6() external returns (bytes32 h) {
        uint256[8] memory A = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        uint256[8] memory B = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        for (uint256 i = 0; i < 8; i++) for (uint256 j = 0; j < 8; j++) {
            uint256 a = A[i]; uint256 b = B[j]; uint256 r;
            assembly {  r := shl(0x10000000000000000, a) mstore(0, h) mstore(0x20, r) h := keccak256(0, 0x40) }
        }
    }
    // shl(0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, a)
    function h7() external returns (bytes32 h) {
        uint256[8] memory A = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        uint256[8] memory B = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        for (uint256 i = 0; i < 8; i++) for (uint256 j = 0; j < 8; j++) {
            uint256 a = A[i]; uint256 b = B[j]; uint256 r;
            assembly {  r := shl(0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, a) mstore(0, h) mstore(0x20, r) h := keccak256(0, 0x40) }
        }
    }
    // shr(1, a)
    function h8() external returns (bytes32 h) {
        uint256[8] memory A = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        uint256[8] memory B = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        for (uint256 i = 0; i < 8; i++) for (uint256 j = 0; j < 8; j++) {
            uint256 a = A[i]; uint256 b = B[j]; uint256 r;
            assembly {  r := shr(1, a) mstore(0, h) mstore(0x20, r) h := keccak256(0, 0x40) }
        }
    }
    // shr(255, a)
    function h9() external returns (bytes32 h) {
        uint256[8] memory A = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        uint256[8] memory B = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        for (uint256 i = 0; i < 8; i++) for (uint256 j = 0; j < 8; j++) {
            uint256 a = A[i]; uint256 b = B[j]; uint256 r;
            assembly {  r := shr(255, a) mstore(0, h) mstore(0x20, r) h := keccak256(0, 0x40) }
        }
    }
    // shr(256, a)
    function h10() external returns (bytes32 h) {
        uint256[8] memory A = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        uint256[8] memory B = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        for (uint256 i = 0; i < 8; i++) for (uint256 j = 0; j < 8; j++) {
            uint256 a = A[i]; uint256 b = B[j]; uint256 r;
            assembly {  r := shr(256, a) mstore(0, h) mstore(0x20, r) h := keccak256(0, 0x40) }
        }
    }
    // shr(0x10000000000000000, a)
    function h11() external returns (bytes32 h) {
        uint256[8] memory A = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        uint256[8] memory B = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        for (uint256 i = 0; i < 8; i++) for (uint256 j = 0; j < 8; j++) {
            uint256 a = A[i]; uint256 b = B[j]; uint256 r;
            assembly {  r := shr(0x10000000000000000, a) mstore(0, h) mstore(0x20, r) h := keccak256(0, 0x40) }
        }
    }
    // sar(0, a)
    function h12() external returns (bytes32 h) {
        uint256[8] memory A = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        uint256[8] memory B = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        for (uint256 i = 0; i < 8; i++) for (uint256 j = 0; j < 8; j++) {
            uint256 a = A[i]; uint256 b = B[j]; uint256 r;
            assembly {  r := sar(0, a) mstore(0, h) mstore(0x20, r) h := keccak256(0, 0x40) }
        }
    }
}
