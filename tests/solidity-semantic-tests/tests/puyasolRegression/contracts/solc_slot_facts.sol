// SPDX-License-Identifier: MIT
pragma solidity ^0.8.29;

/// A slot parameter the function reassigns is not the constant its callers pass.
contract SlotParam {
    struct S { uint256 a; uint256 b; }
    uint256 x0; uint256 x1; uint256 x2;
    mapping(uint256 => S) m; // slot 3
    function _w(uint256 s, uint256 k, uint256 v) private {
        s = uint256(keccak256(abi.encode(k, uint256(3)))) + 1;
        assembly { sstore(s, v) }
    }
    function _w2(uint256 s, uint256 k, uint256 v) private {
        assembly {
            mstore(0, k)
            mstore(0x20, 3)
            s := add(keccak256(0, 0x40), 1)
            sstore(s, v)
        }
    }
    function set(uint256 k, uint256 v) external { _w(0, k, v); }
    function set2(uint256 k, uint256 v) external { _w2(0, k, v); }
    function b(uint256 k) external view returns (uint256) { return m[k].b; }
}

/// uint128 slot arithmetic wraps at 128 bits: A + B is big[3].
contract NarrowSlot layout at 2**64 {
    uint256[10] public big;
    uint128 constant A = type(uint128).max;
    uint128 constant B = 2**64 + 4;
    function _w(uint256 s) private { assembly { sstore(s, 7) } }
    function f() external { unchecked { _w(uint256(A + B)); } }
}

/// Yul memory access derived from a named array only stays in its territory as base + constant.
contract YulMemoryTerritory {
    function below() external pure returns (uint256 r) {
        uint256[] memory a = new uint256[](1);
        uint256[] memory b = new uint256[](1);
        assembly { mstore(sub(b, 0x20), 5) } // a[0]
        r = a[0];
    }
    function masked() external pure returns (uint256 r) {
        uint256[] memory a = new uint256[](1);
        uint256[] memory b = new uint256[](1);
        assembly { mstore(add(and(b, not(0x3f)), 0x20), 6) } // b & ~0x3f = a: a[0]
        r = a[0] + b.length;
    }
    function readNeighbour() external pure returns (uint256 r) {
        bytes memory a = new bytes(0);
        uint256[2] memory b;
        b[0] = 7;
        assembly { r := mload(add(a, 0x20)) } // b[0]: past a's length
    }
    function writeNeighbour() external pure returns (uint256) {
        bytes memory a = new bytes(0);
        uint256[2] memory b;
        assembly { mstore(add(a, 0x20), 9) }
        return b[0];
    }
    function safeRead() external pure returns (uint256 r) {
        bytes memory a = new bytes(0);
        uint256[2] memory b;
        b[0] = 7;
        assembly ("memory-safe") { r := mload(a) }
        r += b[0];
    }
    function scratch(uint256 x) external pure returns (bytes32 h, uint256 r) {
        uint256[] memory a = new uint256[](1);
        a[0] = x;
        assembly { mstore(0, x) mstore(0x20, 1) h := keccak256(0, 0x40) }
        r = a[0];
    }
}

/// Yul writes only to the scratch words [0, 0x40): allocations after it still start zeroed and the
/// free-memory pointer is intact (no raw-write checks are emitted).
contract ScratchWrites {
    function fresh() external pure returns (uint256 a, uint256 b, uint256 c) {
        assembly { mstore(0, not(0)) mstore(0x20, not(0)) }
        uint256[] memory x = new uint256[](2);
        bytes memory y = new bytes(33);
        bytes memory e = abi.encode(uint256(5), uint256(6));
        a = x[0] + x[1];
        b = uint256(bytes32(y)) + uint8(y[32]);
        c = e.length * 100 + uint8(e[63]);
    }
}
