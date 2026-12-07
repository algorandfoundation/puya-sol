// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// Yul division and modulo by zero, by one and by -1, operands held in Yul variables, and operands that fold to a
// constant over a cross product of edge values. h<...>() chains a keccak256 over every result; the expression is the
// comment above each function.
contract YulEdgeValuesZeroDivisorFolded2 {
    // shl(k, a)
    function h0() external returns (bytes32 h) {
        uint256[8] memory A = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        uint256[8] memory B = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        for (uint256 i = 0; i < 8; i++) for (uint256 j = 0; j < 8; j++) {
            uint256 a = A[i]; uint256 b = B[j]; uint256 r;
            assembly { let k := 256 r := shl(k, a) mstore(0, h) mstore(0x20, r) h := keccak256(0, 0x40) }
        }
    }
    // sar(k, a)
    function h1() external returns (bytes32 h) {
        uint256[8] memory A = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        uint256[8] memory B = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        for (uint256 i = 0; i < 8; i++) for (uint256 j = 0; j < 8; j++) {
            uint256 a = A[i]; uint256 b = B[j]; uint256 r;
            assembly { let k := 255 r := sar(k, a) mstore(0, h) mstore(0x20, r) h := keccak256(0, 0x40) }
        }
    }
    // signextend(k, a)
    function h2() external returns (bytes32 h) {
        uint256[8] memory A = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        uint256[8] memory B = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        for (uint256 i = 0; i < 8; i++) for (uint256 j = 0; j < 8; j++) {
            uint256 a = A[i]; uint256 b = B[j]; uint256 r;
            assembly { let k := 31 r := signextend(k, a) mstore(0, h) mstore(0x20, r) h := keccak256(0, 0x40) }
        }
    }
    // shr(k, a)
    function h3() external returns (bytes32 h) {
        uint256[8] memory A = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        uint256[8] memory B = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        for (uint256 i = 0; i < 8; i++) for (uint256 j = 0; j < 8; j++) {
            uint256 a = A[i]; uint256 b = B[j]; uint256 r;
            assembly { let k := 0x10000000000000000 r := shr(k, a) mstore(0, h) mstore(0x20, r) h := keccak256(0, 0x40) }
        }
    }
    // add(add(not(0), 2), a)
    function h4() external returns (bytes32 h) {
        uint256[8] memory A = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        uint256[8] memory B = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        for (uint256 i = 0; i < 8; i++) for (uint256 j = 0; j < 8; j++) {
            uint256 a = A[i]; uint256 b = B[j]; uint256 r;
            assembly {  r := add(add(not(0), 2), a) mstore(0, h) mstore(0x20, r) h := keccak256(0, 0x40) }
        }
    }
    // add(sub(1, 2), a)
    function h5() external returns (bytes32 h) {
        uint256[8] memory A = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        uint256[8] memory B = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        for (uint256 i = 0; i < 8; i++) for (uint256 j = 0; j < 8; j++) {
            uint256 a = A[i]; uint256 b = B[j]; uint256 r;
            assembly {  r := add(sub(1, 2), a) mstore(0, h) mstore(0x20, r) h := keccak256(0, 0x40) }
        }
    }
    // add(mul(not(0), not(0)), a)
    function h6() external returns (bytes32 h) {
        uint256[8] memory A = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        uint256[8] memory B = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        for (uint256 i = 0; i < 8; i++) for (uint256 j = 0; j < 8; j++) {
            uint256 a = A[i]; uint256 b = B[j]; uint256 r;
            assembly {  r := add(mul(not(0), not(0)), a) mstore(0, h) mstore(0x20, r) h := keccak256(0, 0x40) }
        }
    }
    // add(sdiv(shl(255, 1), not(0)), a)
    function h7() external returns (bytes32 h) {
        uint256[8] memory A = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        uint256[8] memory B = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        for (uint256 i = 0; i < 8; i++) for (uint256 j = 0; j < 8; j++) {
            uint256 a = A[i]; uint256 b = B[j]; uint256 r;
            assembly {  r := add(sdiv(shl(255, 1), not(0)), a) mstore(0, h) mstore(0x20, r) h := keccak256(0, 0x40) }
        }
    }
    // add(signextend(0, 0x1ff), a)
    function h8() external returns (bytes32 h) {
        uint256[8] memory A = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        uint256[8] memory B = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        for (uint256 i = 0; i < 8; i++) for (uint256 j = 0; j < 8; j++) {
            uint256 a = A[i]; uint256 b = B[j]; uint256 r;
            assembly {  r := add(signextend(0, 0x1ff), a) mstore(0, h) mstore(0x20, r) h := keccak256(0, 0x40) }
        }
    }
    // add(byte(0, shl(248, 0xab)), a)
    function h9() external returns (bytes32 h) {
        uint256[8] memory A = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        uint256[8] memory B = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        for (uint256 i = 0; i < 8; i++) for (uint256 j = 0; j < 8; j++) {
            uint256 a = A[i]; uint256 b = B[j]; uint256 r;
            assembly {  r := add(byte(0, shl(248, 0xab)), a) mstore(0, h) mstore(0x20, r) h := keccak256(0, 0x40) }
        }
    }
    // add(sar(1, not(0)), a)
    function h10() external returns (bytes32 h) {
        uint256[8] memory A = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        uint256[8] memory B = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        for (uint256 i = 0; i < 8; i++) for (uint256 j = 0; j < 8; j++) {
            uint256 a = A[i]; uint256 b = B[j]; uint256 r;
            assembly {  r := add(sar(1, not(0)), a) mstore(0, h) mstore(0x20, r) h := keccak256(0, 0x40) }
        }
    }
    // add(exp(2, 256), a)
    function h11() external returns (bytes32 h) {
        uint256[8] memory A = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        uint256[8] memory B = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        for (uint256 i = 0; i < 8; i++) for (uint256 j = 0; j < 8; j++) {
            uint256 a = A[i]; uint256 b = B[j]; uint256 r;
            assembly {  r := add(exp(2, 256), a) mstore(0, h) mstore(0x20, r) h := keccak256(0, 0x40) }
        }
    }
    // add(exp(2, 255), a)
    function h12() external returns (bytes32 h) {
        uint256[8] memory A = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        uint256[8] memory B = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        for (uint256 i = 0; i < 8; i++) for (uint256 j = 0; j < 8; j++) {
            uint256 a = A[i]; uint256 b = B[j]; uint256 r;
            assembly {  r := add(exp(2, 255), a) mstore(0, h) mstore(0x20, r) h := keccak256(0, 0x40) }
        }
    }
    // add(exp(0, 0), a)
    function h13() external returns (bytes32 h) {
        uint256[8] memory A = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        uint256[8] memory B = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        for (uint256 i = 0; i < 8; i++) for (uint256 j = 0; j < 8; j++) {
            uint256 a = A[i]; uint256 b = B[j]; uint256 r;
            assembly {  r := add(exp(0, 0), a) mstore(0, h) mstore(0x20, r) h := keccak256(0, 0x40) }
        }
    }
    // add(addmod(not(0), not(0), 7), a)
    function h14() external returns (bytes32 h) {
        uint256[8] memory A = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        uint256[8] memory B = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        for (uint256 i = 0; i < 8; i++) for (uint256 j = 0; j < 8; j++) {
            uint256 a = A[i]; uint256 b = B[j]; uint256 r;
            assembly {  r := add(addmod(not(0), not(0), 7), a) mstore(0, h) mstore(0x20, r) h := keccak256(0, 0x40) }
        }
    }
    // add(mulmod(not(0), not(0), not(0)), a)
    function h15() external returns (bytes32 h) {
        uint256[8] memory A = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        uint256[8] memory B = [uint256(0x0), 0x1, 0x7, 0xff, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        for (uint256 i = 0; i < 8; i++) for (uint256 j = 0; j < 8; j++) {
            uint256 a = A[i]; uint256 b = B[j]; uint256 r;
            assembly {  r := add(mulmod(not(0), not(0), not(0)), a) mstore(0, h) mstore(0x20, r) h := keccak256(0, 0x40) }
        }
    }
}
