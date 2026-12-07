// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// Yul byte, signextend, exp, addmod and mulmod over a cross product of edge values. h<...>() chains a keccak256 over
// every result; d_<op>(a, b, c) runs one.
contract YulEdgeValuesByteExpModular {
    function d_byte(uint256 a, uint256 b, uint256 c) external pure returns (uint256 r) { assembly { r := byte(a, b) } }
    function h_byte() external pure returns (bytes32 h) {
        uint256[11] memory A = [uint256(0x0), 0x1, 0x8, 0x1e, 0x1f, 0x20, 0xff, 0x100, 0x101, 0x10000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        uint256[9] memory B = [uint256(0x0), 0x1, 0x7, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xfffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffe, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f20];
        for (uint256 i = 0; i < 11; i++) for (uint256 j = 0; j < 9; j++) {
            uint256 a = A[i]; uint256 b; uint256 c; b; c; b = B[j]; uint256 r;
            assembly { r := byte(a, b) mstore(0, h) mstore(0x20, r) h := keccak256(0, 0x40) }
        }
    }
    function d_signextend(uint256 a, uint256 b, uint256 c) external pure returns (uint256 r) { assembly { r := signextend(a, b) } }
    function h_signextend() external pure returns (bytes32 h) {
        uint256[11] memory A = [uint256(0x0), 0x1, 0x8, 0x1e, 0x1f, 0x20, 0xff, 0x100, 0x101, 0x10000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        uint256[16] memory B = [uint256(0x0), 0x1, 0x7, 0x10000000000000000, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xfffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffe, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x7f, 0x80, 0xff, 0x17f, 0x1ff, 0x8000, 0x7fff, 0xff80];
        for (uint256 i = 0; i < 11; i++) for (uint256 j = 0; j < 16; j++) {
            uint256 a = A[i]; uint256 b; uint256 c; b; c; b = B[j]; uint256 r;
            assembly { r := signextend(a, b) mstore(0, h) mstore(0x20, r) h := keccak256(0, 0x40) }
        }
    }
    function d_exp(uint256 a, uint256 b, uint256 c) external pure returns (uint256 r) { assembly { r := exp(a, b) } }
    function h_exp() external pure returns (bytes32 h) {
        uint256[8] memory A = [uint256(0x0), 0x1, 0x2, 0x3, 0xa, 0x100, 0x100000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        uint256[8] memory B = [uint256(0x0), 0x1, 0x2, 0x3, 0x40, 0xff, 0x100, 0x101];
        for (uint256 i = 0; i < 8; i++) for (uint256 j = 0; j < 8; j++) {
            uint256 a = A[i]; uint256 b; uint256 c; b; c; b = B[j]; uint256 r;
            assembly { r := exp(a, b) mstore(0, h) mstore(0x20, r) h := keccak256(0, 0x40) }
        }
    }
    function d_addmod(uint256 a, uint256 b, uint256 c) external pure returns (uint256 r) { assembly { r := addmod(a, b, c) } }
    function h_addmod() external pure returns (bytes32 h) {
        uint256[4] memory A = [uint256(0x0), 0x1, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000];
        uint256[4] memory B = [uint256(0x0), 0x1, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0xfffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffe];
        uint256[7] memory C = [uint256(0x0), 0x1, 0x2, 0x7, 0x10000000000000003, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        for (uint256 i = 0; i < 4; i++) for (uint256 j = 0; j < 4; j++) for (uint256 k = 0; k < 7; k++) {
            uint256 a = A[i]; uint256 b; uint256 c; b; c; b = B[j]; c = C[k]; uint256 r;
            assembly { r := addmod(a, b, c) mstore(0, h) mstore(0x20, r) h := keccak256(0, 0x40) }
        }
    }
    function d_mulmod(uint256 a, uint256 b, uint256 c) external pure returns (uint256 r) { assembly { r := mulmod(a, b, c) } }
    function h_mulmod() external pure returns (bytes32 h) {
        uint256[5] memory A = [uint256(0x0), 0x1, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0x8000000000000000000000000000000000000000000000000000000000000000, 0x3];
        uint256[4] memory B = [uint256(0x0), 0x2, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff, 0xfffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffe];
        uint256[7] memory C = [uint256(0x0), 0x1, 0x2, 0x7, 0x10000000000000003, 0x8000000000000000000000000000000000000000000000000000000000000000, 0xffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff];
        for (uint256 i = 0; i < 5; i++) for (uint256 j = 0; j < 4; j++) for (uint256 k = 0; k < 7; k++) {
            uint256 a = A[i]; uint256 b; uint256 c; b; c; b = B[j]; c = C[k]; uint256 r;
            assembly { r := mulmod(a, b, c) mstore(0, h) mstore(0x20, r) h := keccak256(0, 0x40) }
        }
    }
}
