// SPDX-License-Identifier: MIT
pragma solidity ^0.8.22;

// External calls to a contract created with new: try success paths, memory and storage arguments encoded after a later
// argument changed them, evaluation order, partial tuple results, struct parameters and results with signed and fixed-
// bytes fields.
contract D {
    struct P { uint256 a; string s; uint8[] xs; }
    uint256 public v = 5;
    function f(uint256 a) external pure returns (uint256, string memory) { return (a + 1, "ok"); }
    function g() external pure {}
    function h(uint256[] memory a, uint256 b) external pure returns (uint256) { return a[0] * 100 + b; }
    function hb(bytes memory a, uint256 b) external pure returns (uint256) { return uint8(a[0]) * 100 + b; }
    function multi() external pure returns (uint256, uint256, uint256) { return (1, 2, 3); }
    function st(P memory p, int8 n, bool b, bytes4 q) external pure returns (P memory, int8, bool, bytes4) { p.a += 1; p.xs[0] = 9; return (p, -n, !b, ~q); }
}
contract CallsToCreatedChild {
    D d; uint256 x; uint256[] sa; bytes sb;
    function mk() external { d = new D(); }
    function tr(uint256 a) external returns (uint256 r, string memory s) {
        try d.f(a) returns (uint256 x_, string memory y) { r = x_; s = y; } catch Error(string memory) { r = 1; } catch Panic(uint256) { r = 2; } catch (bytes memory) { r = 3; }
        try d.g() {} catch {}
        try d.v() returns (uint256 q) { r += q; } catch {}
    }
    function trNew() external returns (uint256 r) { try new D() returns (D n) { r = n.v(); } catch { r = 99; } }
    function mut(uint256[] memory a) internal pure returns (uint256) { a[0] = 7; return 5; }
    function memMut() external returns (uint256) { uint256[] memory a = new uint256[](1); a[0] = 1; return d.h(a, mut(a)); }
    function bmut(bytes memory a) internal pure returns (uint256) { a[0] = 0x07; return 5; }
    function bytesMut() external returns (uint256) { bytes memory a = new bytes(1); a[0] = 0x01; return d.hb(a, bmut(a)); }
    function smut() internal returns (uint256) { sa[0] = 9; return 5; }
    function storMut() external returns (uint256) { delete sa; sa.push(1); return d.h(sa, smut()); }
    function sbmut() internal returns (uint256) { sb = hex"09"; return 5; }
    function storBytesMut() external returns (uint256) { sb = hex"01"; return d.hb(sb, sbmut()); }
    function t(uint256 v) internal returns (uint256) { x = x * 10 + v; return v; }
    function getD(uint256) internal view returns (D) { return d; }
    function mk1(uint256 v) internal pure returns (uint256[] memory a) { a = new uint256[](1); a[0] = v; }
    function order() external returns (uint256 r, uint256 o) { x = 0; r = getD(t(1)).h(mk1(t(2)), t(3)); o = x; }
    function partialRet() external returns (uint256 r) { (, uint256 b, ) = d.multi(); (uint256 a, , uint256 c) = d.multi(); r = a * 100 + b * 10 + c; }
    function getter() external returns (uint256) { return d.v() + D(address(d)).v(); }
    function structCall() external returns (uint256 a, string memory s, uint8 x0, int8 n, bool b, bytes4 q, uint256 orig) {
        uint8[] memory xs = new uint8[](2); xs[0] = 3;
        D.P memory p = D.P(41, "str", xs);
        D.P memory r;
        (r, n, b, q) = d.st(p, -5, false, 0x00ff00ff);
        a = r.a; s = r.s; x0 = r.xs[0]; orig = p.a * 10 + p.xs[0];
    }
}
