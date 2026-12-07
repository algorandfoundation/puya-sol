// SPDX-License-Identifier: MIT
pragma solidity ^0.8.22;

// Internal function pointers in storage arrays, mappings, struct members and memory arrays, their comparison and a
// deleted pointer's call; user-defined operators; library functions with storage parameters and using-for; free
// functions, overloads, tuples and conditionals of storage pointers.
type Fix is uint128;
using {fadd as +, fneg as -, feq as ==, flt as <} for Fix global;
function fadd(Fix a, Fix b) pure returns (Fix) { return Fix.wrap(Fix.unwrap(a) + Fix.unwrap(b)); }
function fneg(Fix a) pure returns (Fix) { return Fix.wrap(type(uint128).max - Fix.unwrap(a)); }
function feq(Fix a, Fix b) pure returns (bool) { return Fix.unwrap(a) == Fix.unwrap(b); }
function flt(Fix a, Fix b) pure returns (bool) { return Fix.unwrap(a) < Fix.unwrap(b); }
library L {
    struct D { uint256[] xs; mapping(uint256 => uint256) m; }
    function push2(D storage d, uint256 v) internal returns (uint256) { d.xs.push(v); d.m[v] = d.xs.length; return d.m[v]; }
    function sq(uint256 a) internal pure returns (uint256) { return a * a; }
    function len(uint256[] memory a) internal pure returns (uint256) { return a.length; }
}
function freeAdd(uint256 a, uint256 b) pure returns (uint256) { return a + b; }
function freeStore(L.D storage d) view returns (uint256) { return d.xs.length; }

contract FunctionPointersOperatorsLibraries {
    using L for L.D; using L for *;
    function pf(uint256 a) internal pure returns (uint256) { return a + 1; }
    function pg() internal pure returns (function(uint256) internal pure returns (uint256)) { return pf; }
    function ph(uint256 a) internal pure returns (uint256) { return a * 2; }
    function fp01(uint256 x) external pure returns (uint256) { return (pf)(x) + pg()(x) + (x > 1 ? pf : ph)(x); }
    struct PS { function(uint256) internal pure returns (uint256) f; uint256 k; }
    function(uint256) internal pure returns (uint256)[2] fs;
    mapping(uint256 => function(uint256) internal pure returns (uint256)) fm;
    PS pst;
    function(uint256) internal pure returns (uint256) fpv;
    function fp02(uint256 x) external returns (uint256 r) {
        fs[0] = pf; fs[1] = ph; fm[5] = ph; pst.f = pf; fpv = ph;
        PS memory s = PS(ph, 3);
        function(uint256) internal pure returns (uint256)[] memory arr = new function(uint256) internal pure returns (uint256)[](2);
        arr[0] = pf; arr[1] = fs[1];
        r = fs[0](x) + fs[1](x) * 10 + fm[5](x) * 100 + pst.f(x) * 1000 + fpv(x) * 10000 + s.f(x) * 100000 + arr[1](arr[0](x));
        r += (fs[0] == pf ? 1 : 0) + (fpv != pf ? 2 : 0);
    }
    function fp03(uint256 k) external returns (uint256) {
        delete fm[5];
        if (k == 0) return fm[5](1);
        function(uint256) internal pure returns (uint256) q = fm[5];
        if (k == 1) q = ph;
        return q(k);
    }
    function op01(uint128 x, uint128 y) external pure returns (uint128, bool, bool) { Fix a = Fix.wrap(x); Fix b = Fix.wrap(y); return (Fix.unwrap(-(a + b)), a == b, a < b); }
    L.D d;
    function lib01(uint256 x) external returns (uint256) { uint256[] memory a = new uint256[](3); return d.push2(x) + x.sq() + L.sq(2) + a.len() + freeAdd(1, 2) + freeStore(d); }
    function ov(bool a) internal pure returns (uint256) { return a ? 1 : 0; }
    function ov(uint256 a) internal pure returns (uint256) { return 2 + a; }
    function ov(uint256 a, uint256 b) internal pure returns (uint256) { return 3 + a + b; }
    function ov(bytes memory a) internal pure returns (uint256) { return 4 + a.length; }
    function ov01() external pure returns (uint256) { return ov(true) + ov(uint256(1)) * 10 + ov(1, 2) * 100 + ov(bytes("ab")) * 1000; }
    uint256 fv;
    function f2() internal pure returns (uint256) { return 1; }
    function ms01(uint256 a) external returns (uint256 r) {
        uint256 x; uint256 y; uint256 z; x = y = z = a; r = x + y + z; ((((r)))) += (((1)));
        uint256[3] memory arr; delete arr[1]; arr[0]++; arr[2] = 9; --arr[2]; r += arr[0] + arr[2] % 7; fv = f2(); r += fv; (r, ) = (r + 1, 5);
        unchecked { return r - 1000; }
    }
    function lu(uint256 a) internal pure returns (uint256) { return a; }
    function li(int256 a) internal pure returns (int256) { return a; }
    function lb32(bytes32 a) internal pure returns (bytes32) { return a; }
    function lbm(bytes memory a) internal pure returns (uint256) { return a.length; }
    function lsm(string memory a) internal pure returns (uint256) { return bytes(a).length; }
    function lb4(bytes4 a) internal pure returns (bytes4) { return a; }
    function lad(address a) internal pure returns (address) { return a; }
    function lt01() external pure returns (uint256 r, int256 s, int256 s2, bytes32 h, bytes4 q, address z) {
        unchecked { r = lu(1 ether) + lu(1e18) + lu(0x10) + lu(2**255) + lu(1 days) + lbm("lit") + lbm(hex"0001") + lsm("str") + lsm(unicode"é"); }
        s = li(-1) + li(5); s2 = li(-2**255); h = lb32("abc") ^ lb32(hex"ff") ^ lb32(0); q = lb4(0x12345678) ^ lb4("ab"); z = lad(address(0));
    }
    uint256 sx;
    function st01(uint256 n) external returns (uint256 r) {
        {} for (uint256 i = 0; i < n; i++) {} while (false) {} do {} while (false); if (true) {} else {} unchecked {} { { r = 1; } }
        uint256 i; for (i = 0; i < 3; i++) {} for (; i < 5; ++i) sx = i; r += i + sx;
        if (n > 100) return 5; else revert();
    }
    function st01v(bool c) external pure { if (c) return; else revert("no"); }
    struct SS { uint256 a; }
    SS s1; SS s2;
    function two() internal view returns (SS storage, SS storage) { return (s1, s2); }
    function one(bool c) internal view returns (SS storage r) { r = c ? s1 : s2; }
    function st02(bool c) external returns (uint256) {
        s1.a = 0; s2.a = 0;
        (SS storage a, SS storage b) = two(); a.a = 1; b.a = 2;
        SS storage p = one(c); p.a += 10;
        (SS storage q, ) = two(); q.a += 100;
        SS storage z = c ? s1 : s2; z.a += 1000;
        return s1.a * 100000 + s2.a;
    }
}
