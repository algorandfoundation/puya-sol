// SPDX-License-Identifier: MIT
pragma solidity ^0.8.27;

// The order in which arguments and their side effects are evaluated: positional and named arguments, struct
// constructors, require and revert with error arguments, events, binary operators, addmod and mulmod, function
// pointers, bound library receivers, super chains, external calls and getters.
library L {
    function addx(uint256 a, uint256 b) internal pure returns (uint256) { return a * 1000 + b; }
    function addm(uint256[] memory a, uint256 b) internal pure returns (uint256) { a[0] += b; return a[0]; }
}
contract A {
    uint256 public x;
    function t(uint256 v) internal returns (uint256) { x = x * 10 + v; return v; }
    function v1() internal virtual returns (uint256) { return t(4); }
    function pubv(uint256 a) public virtual returns (uint256) { return a + 1; }
}
contract B is A {
    function v1() internal virtual override returns (uint256) { return t(5) + super.v1(); }
    function pubv(uint256 a) public virtual override returns (uint256) { return super.pubv(a) * 2; }
}
contract EvaluationOrderOfArguments is B {
    using L for uint256;
    using L for uint256[];
    error Err(uint256 a, uint256 b);
    event Ev(uint256 a, uint256 indexed b, uint256 c);
    struct S { uint256 a; uint256 b; uint256 c; }
    S public ss;

    function v1() internal override returns (uint256) { return t(6) + super.v1(); }
    function pubv(uint256 a) public override returns (uint256) { return super.pubv(a) + 3; }
    function f3(uint256 a, uint256 b, uint256 c) internal pure returns (uint256) { return a * 100 + b * 10 + c; }
    function msgf() internal returns (string memory) { x = x * 10 + 7; return "boom"; }
    function sel(function(uint256,uint256,uint256) internal pure returns (uint256) p) internal
        returns (function(uint256,uint256,uint256) internal pure returns (uint256)) { x = x * 10 + 9; return p; }
    function multi() internal returns (uint256, uint256, uint256) { return (t(1), t(2), t(3)); }

    function orderPos() external returns (uint256 r, uint256 o) { x = 0; r = f3(t(1), t(2), t(3)); o = x; }
    function orderNamed() external returns (uint256 r, uint256 o) { x = 0; r = f3({c: t(1), a: t(2), b: t(3)}); o = x; }
    function structNamed() external returns (uint256 r, uint256 o) { x = 0; S memory s = S({c: t(1), a: t(2), b: t(3)}); r = s.a * 100 + s.b * 10 + s.c; o = x; }
    function structPos() external returns (uint256 r, uint256 o) { x = 0; S memory s = S(t(1), t(2), t(3)); r = s.a * 100 + s.b * 10 + s.c; o = x; }
    function structStorageNamed() external returns (uint256 r, uint256 o) { x = 0; ss = S({c: t(1), a: t(2), b: t(3)}); r = ss.a * 100 + ss.b * 10 + ss.c; o = x; }
    function reqErr(bool c) external returns (uint256) { x = 0; require(c, Err(t(1), t(2))); return x; }
    function reqStr(bool c) external returns (uint256) { x = 0; require(c, msgf()); return x; }
    function reqCondEffect(uint256 k) external returns (uint256) { x = 0; require(t(k) > 0, Err(t(1), x)); return x; }
    function emitOrder() external returns (uint256) { x = 0; emit Ev(t(1), t(2), t(3)); return x; }
    function emitNamed() external returns (uint256) { x = 0; emit Ev({c: t(1), a: t(2), b: t(3)}); return x; }
    function binOrder() external returns (uint256 r, uint256 o) { x = 0; r = t(5) - t(1) + t(2) * t(3); o = x; }
    function addmodOrder() external returns (uint256 r, uint256 o) { x = 0; r = addmod(t(1), t(2), t(3)); o = x; }
    function mulmodOrder() external returns (uint256 r, uint256 o) { x = 0; r = mulmod(t(4), t(2), t(3)); o = x; }
    function ptrOrder() external returns (uint256 r, uint256 o) { x = 0; r = sel(f3)(t(1), t(2), t(3)); o = x; }
    function ptrLocal(bool w) external returns (uint256 r, uint256 o) {
        x = 0; function(uint256,uint256,uint256) internal pure returns (uint256) p = f3;
        if (w) p = g3;
        r = p(t(1), t(2), t(3)); o = x;
    }
    function g3(uint256 a, uint256 b, uint256 c) internal pure returns (uint256) { return c * 100 + b * 10 + a; }
    function boundOrder() external returns (uint256 r, uint256 o) { x = 0; r = t(1).addx(t(2)); o = x; }
    function boundMem() external pure returns (uint256 r, uint256 o) { uint256[] memory a = new uint256[](2); a[0] = 5; r = a.addm(3); o = a[0]; }
    function superChain() external returns (uint256 r, uint256 o) { x = 0; r = v1(); o = x; }
    function superPub() external returns (uint256) { return pubv(1); }
    function basePub() external returns (uint256) { return A.pubv(1) * 100 + B.pubv(1); }
    function partialTup() external returns (uint256 r, uint256 o) { x = 0; (uint256 a, , uint256 c) = multi(); (, uint256 b2, ) = multi(); r = a * 100 + b2 * 10 + c; o = x; }
    function partialAssign() external returns (uint256 r, uint256 o) { x = 0; uint256 a; uint256 c; (a, , c) = multi(); (, a, ) = multi(); r = a * 10 + c; o = x; }
    function discard() external returns (uint256) { x = 0; multi(); t(4); f3(t(5), 1, 1); return x; }
    function fact(uint256 n) public pure returns (uint256) { return n <= 1 ? 1 : n * fact(n - 1); }
    function isEven(uint256 n) public pure returns (bool) { return n == 0 ? true : isOdd(n - 1); }
    function isOdd(uint256 n) public pure returns (bool) { return n == 0 ? false : isEven(n - 1); }
    function memAlias() external pure returns (uint256 r) {
        uint256[] memory a = new uint256[](2); a[0] = 1; a[1] = 2;
        r = two(a, a);
        r = r * 1000 + a[0] * 10 + a[1];
    }
    function two(uint256[] memory p, uint256[] memory q) internal pure returns (uint256) { p[0] = 7; q[1] = 9; return p[1] * 10 + q[0]; }
    function condCall(bool c) external returns (uint256 r, uint256 o) { x = 0; r = c ? t(1) : t(2); o = x; }
    function shortCircuit(bool c) external returns (bool r, uint256 o) { x = 0; r = c && t(1) > 0 || t(2) > 5; o = x; }
    function assignOrder() external returns (uint256 r, uint256 o) { x = 0; uint256[3] memory a; a[t(1)] = t(2); r = a[1]; o = x; }
    function compoundOrder() external returns (uint256 r, uint256 o) { x = 0; uint256[3] memory a; a[1] = 5; a[t(1)] += t(2); r = a[1]; o = x; }
    function revertErr(bool c) external returns (uint256) { x = 0; if (c) revert Err(t(1), t(2)); return 5; }
    function namedErr() external returns (uint256) { x = 0; require(x == 0, Err({b: t(1), a: t(2)})); return x; }
}
