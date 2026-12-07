// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// Modifier chains: storage-pointer and memory modifier parameters, a placeholder run twice with an argument reading
// the named return, arguments evaluated on every entry, one modifier twice on a function, a placeholder inside a loop,
// a return before the placeholder.
contract ModifierChainForms {
    uint256 public trace;
    struct S { uint256 a; uint256 b; }
    S s1; S s2;
    mapping(uint256 => S) ms;
    function reset() public { trace = 0; s1 = S(1, 2); s2 = S(3, 4); ms[7] = S(5, 6); }
    function _mark(uint256 d) internal returns (uint256) { trace = trace * 10 + d; return d; }

    modifier bump(S storage s) { s.a += 10; _; s.b += 100; }
    function ref() internal view returns (S storage) { return s2; }
    function stA() public bump(s1) returns (uint256) { return s1.a * 1000 + s1.b; }
    function stCall() public bump(ref()) returns (uint256) { return s2.a * 1000 + s2.b; }
    function stCond(bool c) public bump(c ? s1 : s2) returns (uint256) { return s1.a * 1000 + s2.a; }
    function stMap(uint256 k) public bump(ms[k]) returns (uint256) { return ms[k].a * 1000 + ms[k].b; }
    function readAll() public view returns (uint256, uint256, uint256, uint256, uint256, uint256) { return (s1.a, s1.b, s2.a, s2.b, ms[7].a, ms[7].b); }

    modifier setFirst(uint256[] memory a) { a[0] = 99; _; a[1] = 77; }
    function memShared(uint256[] memory m) public setFirst(m) returns (uint256, uint256) { return (m[0], m[1]); }
    function memFresh() public setFirst(new uint256[](2)) returns (uint256) { return 5; }

    modifier twice() { _; _; }
    modifier le(uint256 v, uint256 bound) { require(v <= bound, "le"); _; }
    modifier marked(uint256 v) { _mark(v); _; _mark(v + 1); }
    function accum() public twice le(r_, 5) returns (uint256 r_) { r_ += 3; }
    function accum2() public twice le(r_, 2) returns (uint256 r_) { r_ += 3; }
    function argsEachEntry() public twice marked(_mark(7)) returns (uint256) { return trace; }
    function sameTwice() public marked(1) marked(3) returns (uint256) { _mark(5); return trace; }

    modifier loopy(uint256 n) { for (uint256 i = 0; i < n; i++) { if (i == 1) continue; _; if (i == 2) break; } _mark(9); }
    function looped(uint256 n) public loopy(n) returns (uint256 r) { _mark(4); r = trace; }
    function loopRet(uint256 n) public loopy(n) returns (uint256) { for (uint256 j = 0; j < 3; j++) { _mark(j + 1); if (j == 1) return 42; } return 7; }

    modifier early(bool stop) { if (stop) { _mark(8); return; } _; _mark(6); }
    function earlyNamed(bool stop) public early(stop) returns (uint256 r, uint256 q) { r = 11; q = 12; }
    function earlyUnnamed(bool stop) public early(stop) returns (uint256, bytes memory) { return (13, hex"aabb"); }
}
