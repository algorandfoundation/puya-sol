// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// Yul add, sub, mul, div, sdiv, mod, smod, not and iszero over a cross product of edge values. h<...>() chains a
// keccak256 over every result; d_<op>(a, b, c) runs one.
contract YulEdgeValuesArithmetic {
    function d_add(uint256 a, uint256 b, uint256 c) external pure returns (uint256 r) { assembly { r := add(a, b) } }
    function h_add() external pure returns (bytes32 h) {
        uint256[8] memory A = [uint256(0x0), 0x1, 0x7, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xfffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffe, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        uint256[8] memory B = [uint256(0x0), 0x1, 0x7, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xfffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffe, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        for (uint256 i = 0; i < 8; i++) for (uint256 j = 0; j < 8; j++) {
            uint256 a = A[i]; uint256 b; uint256 c; b; c; b = B[j]; uint256 r;
            assembly { r := add(a, b) mstore(0, h) mstore(0x20, r) h := keccak256(0, 0x40) }
        }
    }
    function d_sub(uint256 a, uint256 b, uint256 c) external pure returns (uint256 r) { assembly { r := sub(a, b) } }
    function h_sub() external pure returns (bytes32 h) {
        uint256[8] memory A = [uint256(0x0), 0x1, 0x7, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xfffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffe, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        uint256[8] memory B = [uint256(0x0), 0x1, 0x7, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xfffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffe, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        for (uint256 i = 0; i < 8; i++) for (uint256 j = 0; j < 8; j++) {
            uint256 a = A[i]; uint256 b; uint256 c; b; c; b = B[j]; uint256 r;
            assembly { r := sub(a, b) mstore(0, h) mstore(0x20, r) h := keccak256(0, 0x40) }
        }
    }
    function d_mul(uint256 a, uint256 b, uint256 c) external pure returns (uint256 r) { assembly { r := mul(a, b) } }
    function h_mul() external pure returns (bytes32 h) {
        uint256[8] memory A = [uint256(0x0), 0x1, 0x7, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xfffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffe, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        uint256[8] memory B = [uint256(0x0), 0x1, 0x7, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xfffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffe, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        for (uint256 i = 0; i < 8; i++) for (uint256 j = 0; j < 8; j++) {
            uint256 a = A[i]; uint256 b; uint256 c; b; c; b = B[j]; uint256 r;
            assembly { r := mul(a, b) mstore(0, h) mstore(0x20, r) h := keccak256(0, 0x40) }
        }
    }
    function d_div(uint256 a, uint256 b, uint256 c) external pure returns (uint256 r) { assembly { r := div(a, b) } }
    function h_div() external pure returns (bytes32 h) {
        uint256[8] memory A = [uint256(0x0), 0x1, 0x7, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xfffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffe, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        uint256[8] memory B = [uint256(0x0), 0x1, 0x7, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xfffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffe, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        for (uint256 i = 0; i < 8; i++) for (uint256 j = 0; j < 8; j++) {
            uint256 a = A[i]; uint256 b; uint256 c; b; c; b = B[j]; uint256 r;
            assembly { r := div(a, b) mstore(0, h) mstore(0x20, r) h := keccak256(0, 0x40) }
        }
    }
    function d_sdiv(uint256 a, uint256 b, uint256 c) external pure returns (uint256 r) { assembly { r := sdiv(a, b) } }
    function h_sdiv() external pure returns (bytes32 h) {
        uint256[8] memory A = [uint256(0x0), 0x1, 0x7, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xfffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffe, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        uint256[8] memory B = [uint256(0x0), 0x1, 0x7, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xfffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffe, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        for (uint256 i = 0; i < 8; i++) for (uint256 j = 0; j < 8; j++) {
            uint256 a = A[i]; uint256 b; uint256 c; b; c; b = B[j]; uint256 r;
            assembly { r := sdiv(a, b) mstore(0, h) mstore(0x20, r) h := keccak256(0, 0x40) }
        }
    }
    function d_mod(uint256 a, uint256 b, uint256 c) external pure returns (uint256 r) { assembly { r := mod(a, b) } }
    function h_mod() external pure returns (bytes32 h) {
        uint256[8] memory A = [uint256(0x0), 0x1, 0x7, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xfffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffe, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        uint256[8] memory B = [uint256(0x0), 0x1, 0x7, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xfffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffe, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        for (uint256 i = 0; i < 8; i++) for (uint256 j = 0; j < 8; j++) {
            uint256 a = A[i]; uint256 b; uint256 c; b; c; b = B[j]; uint256 r;
            assembly { r := mod(a, b) mstore(0, h) mstore(0x20, r) h := keccak256(0, 0x40) }
        }
    }
    function d_smod(uint256 a, uint256 b, uint256 c) external pure returns (uint256 r) { assembly { r := smod(a, b) } }
    function h_smod() external pure returns (bytes32 h) {
        uint256[8] memory A = [uint256(0x0), 0x1, 0x7, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xfffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffe, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        uint256[8] memory B = [uint256(0x0), 0x1, 0x7, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xfffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffe, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        for (uint256 i = 0; i < 8; i++) for (uint256 j = 0; j < 8; j++) {
            uint256 a = A[i]; uint256 b; uint256 c; b; c; b = B[j]; uint256 r;
            assembly { r := smod(a, b) mstore(0, h) mstore(0x20, r) h := keccak256(0, 0x40) }
        }
    }
    function d_not(uint256 a, uint256 b, uint256 c) external pure returns (uint256 r) { assembly { r := not(a) } }
    function h_not() external pure returns (bytes32 h) {
        uint256[8] memory A = [uint256(0x0), 0x1, 0x7, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xfffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffe, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        for (uint256 i = 0; i < 8; i++) {
            uint256 a = A[i]; uint256 b; uint256 c; b; c; uint256 r;
            assembly { r := not(a) mstore(0, h) mstore(0x20, r) h := keccak256(0, 0x40) }
        }
    }
    function d_iszero(uint256 a, uint256 b, uint256 c) external pure returns (uint256 r) { assembly { r := iszero(a) } }
    function h_iszero() external pure returns (bytes32 h) {
        uint256[8] memory A = [uint256(0x0), 0x1, 0x7, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xfffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffe, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        for (uint256 i = 0; i < 8; i++) {
            uint256 a = A[i]; uint256 b; uint256 c; b; c; uint256 r;
            assembly { r := iszero(a) mstore(0, h) mstore(0x20, r) h := keccak256(0, 0x40) }
        }
    }
}
