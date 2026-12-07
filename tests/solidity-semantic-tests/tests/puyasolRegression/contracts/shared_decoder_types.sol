// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

/// Calldata arrays of structs that share a layout and differ in name: one decoder serves both, and each
/// caller receives its own type.
contract SharedDecoderTypes {
    struct A { uint256 x; uint256 y; }
    struct B { uint256 p; uint256 q; }
    struct WrapA { A inner; uint64 tag; }
    struct WrapB { B inner; uint64 tag; }

    function sumA(A[] calldata a) external pure returns (uint256 r) {
        uint256 o;
        assembly { o := a.offset }
        A[] memory m = a;
        for (uint256 i = 0; i < m.length; ++i) r += m[i].x * 3 + m[i].y;
        r += o * 0;
    }

    function sumB(B[] calldata b) external pure returns (uint256 r) {
        uint256 o;
        assembly { o := b.offset }
        B[] memory m = b;
        for (uint256 i = 0; i < m.length; ++i) r += m[i].p * 5 + m[i].q;
        r += o * 0;
    }

    function fixedA(A[2] calldata a) external pure returns (uint256 r) {
        uint256 o;
        assembly { o := a }
        A[2] memory m = a;
        r = m[0].x + m[1].y * 7 + o * 0;
    }

    function fixedB(B[2] calldata b) external pure returns (uint256 r) {
        uint256 o;
        assembly { o := b }
        B[2] memory m = b;
        r = m[0].q + m[1].p * 11 + o * 0;
    }

    function wrapA(WrapA[] calldata a) external pure returns (uint256 r) {
        uint256 o;
        assembly { o := a.offset }
        WrapA[] memory m = a;
        for (uint256 i = 0; i < m.length; ++i) r += m[i].inner.x + m[i].inner.y * 2 + m[i].tag;
        r += o * 0;
    }

    function wrapB(WrapB[] calldata b) external pure returns (uint256 r) {
        uint256 o;
        assembly { o := b.offset }
        WrapB[] memory m = b;
        for (uint256 i = 0; i < m.length; ++i) r += m[i].inner.p * 2 + m[i].inner.q + m[i].tag;
        r += o * 0;
    }

    function tailB(B[] calldata b) external pure returns (uint256 r) {
        uint256 o;
        assembly { o := b.offset }
        B[] memory m = b[1:];
        r = m.length * 1000 + m[0].p + m[0].q + o * 0;
    }

    function both(A[] calldata a, B[] calldata b) external pure returns (uint256 r) {
        uint256 o;
        assembly { o := add(a.offset, b.offset) }
        A[] memory ma = a;
        B[] memory mb = b;
        r = ma[0].x + mb[0].q * 100 + o * 0;
    }
}
