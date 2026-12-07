// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// Yul shifts, signextend, byte and exp with one constant operand (at, below and past the word width) over a cross
// product of edge values. h<...>() chains a keccak256 over every result; the expression is the comment above each
// function.
contract YulEdgeValuesConstantOperand3 {
    // byte(0x10000000000000000, a)
    function h0() external returns (bytes32 h) {
        uint256[8] memory A = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        uint256[8] memory B = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        for (uint256 i = 0; i < 8; i++) for (uint256 j = 0; j < 8; j++) {
            uint256 a = A[i]; uint256 b = B[j]; uint256 r;
            assembly {  r := byte(0x10000000000000000, a) mstore(0, h) mstore(0x20, r) h := keccak256(0, 0x40) }
        }
    }
    // exp(2, and(a, 0x1ff))
    function h1() external returns (bytes32 h) {
        uint256[8] memory A = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        uint256[8] memory B = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        for (uint256 i = 0; i < 8; i++) for (uint256 j = 0; j < 8; j++) {
            uint256 a = A[i]; uint256 b = B[j]; uint256 r;
            assembly {  r := exp(2, and(a, 0x1ff)) mstore(0, h) mstore(0x20, r) h := keccak256(0, 0x40) }
        }
    }
    // exp(256, and(a, 0x3f))
    function h2() external returns (bytes32 h) {
        uint256[8] memory A = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        uint256[8] memory B = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        for (uint256 i = 0; i < 8; i++) for (uint256 j = 0; j < 8; j++) {
            uint256 a = A[i]; uint256 b = B[j]; uint256 r;
            assembly {  r := exp(256, and(a, 0x3f)) mstore(0, h) mstore(0x20, r) h := keccak256(0, 0x40) }
        }
    }
    // exp(2, a)
    function h3() external returns (bytes32 h) {
        uint256[8] memory A = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        uint256[8] memory B = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        for (uint256 i = 0; i < 8; i++) for (uint256 j = 0; j < 8; j++) {
            uint256 a = A[i]; uint256 b = B[j]; uint256 r;
            assembly {  r := exp(2, a) mstore(0, h) mstore(0x20, r) h := keccak256(0, 0x40) }
        }
    }
    // exp(256, a)
    function h4() external returns (bytes32 h) {
        uint256[8] memory A = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        uint256[8] memory B = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        for (uint256 i = 0; i < 8; i++) for (uint256 j = 0; j < 8; j++) {
            uint256 a = A[i]; uint256 b = B[j]; uint256 r;
            assembly {  r := exp(256, a) mstore(0, h) mstore(0x20, r) h := keccak256(0, 0x40) }
        }
    }
    // exp(a, 0)
    function h5() external returns (bytes32 h) {
        uint256[8] memory A = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        uint256[8] memory B = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        for (uint256 i = 0; i < 8; i++) for (uint256 j = 0; j < 8; j++) {
            uint256 a = A[i]; uint256 b = B[j]; uint256 r;
            assembly {  r := exp(a, 0) mstore(0, h) mstore(0x20, r) h := keccak256(0, 0x40) }
        }
    }
    // exp(a, 1)
    function h6() external returns (bytes32 h) {
        uint256[8] memory A = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        uint256[8] memory B = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        for (uint256 i = 0; i < 8; i++) for (uint256 j = 0; j < 8; j++) {
            uint256 a = A[i]; uint256 b = B[j]; uint256 r;
            assembly {  r := exp(a, 1) mstore(0, h) mstore(0x20, r) h := keccak256(0, 0x40) }
        }
    }
    // exp(a, 2)
    function h7() external returns (bytes32 h) {
        uint256[8] memory A = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        uint256[8] memory B = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        for (uint256 i = 0; i < 8; i++) for (uint256 j = 0; j < 8; j++) {
            uint256 a = A[i]; uint256 b = B[j]; uint256 r;
            assembly {  r := exp(a, 2) mstore(0, h) mstore(0x20, r) h := keccak256(0, 0x40) }
        }
    }
    // exp(0, a)
    function h8() external returns (bytes32 h) {
        uint256[8] memory A = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        uint256[8] memory B = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        for (uint256 i = 0; i < 8; i++) for (uint256 j = 0; j < 8; j++) {
            uint256 a = A[i]; uint256 b = B[j]; uint256 r;
            assembly {  r := exp(0, a) mstore(0, h) mstore(0x20, r) h := keccak256(0, 0x40) }
        }
    }
    // exp(1, a)
    function h9() external returns (bytes32 h) {
        uint256[8] memory A = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        uint256[8] memory B = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        for (uint256 i = 0; i < 8; i++) for (uint256 j = 0; j < 8; j++) {
            uint256 a = A[i]; uint256 b = B[j]; uint256 r;
            assembly {  r := exp(1, a) mstore(0, h) mstore(0x20, r) h := keccak256(0, 0x40) }
        }
    }
    // exp(3, and(a, 0xff))
    function h10() external returns (bytes32 h) {
        uint256[8] memory A = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        uint256[8] memory B = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        for (uint256 i = 0; i < 8; i++) for (uint256 j = 0; j < 8; j++) {
            uint256 a = A[i]; uint256 b = B[j]; uint256 r;
            assembly {  r := exp(3, and(a, 0xff)) mstore(0, h) mstore(0x20, r) h := keccak256(0, 0x40) }
        }
    }
}
