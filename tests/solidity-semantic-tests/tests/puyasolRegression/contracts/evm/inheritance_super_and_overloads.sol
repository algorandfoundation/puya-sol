// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// super through a diamond, direct base calls, overloads with one overridden through super, a public state variable and
// mapping overriding interface functions, a virtual modifier overridden twice, a private base function.
interface IG { function g() external view returns (uint256); function h(uint256) external view returns (uint256); }
contract X {
    uint256 public t;
    function reset() public { t = 0; }
    function f() public virtual returns (uint256) { t = t * 10 + 1; return 1; }
    function g() external view virtual returns (uint256) { return 11; }
    function over(uint256 a) public virtual returns (uint256) { t = t * 10 + 5; return a; }
    function over(uint256 a, uint256 b) public virtual returns (uint256) { t = t * 10 + 6; return a + b; }
    function over(bytes32 a) public virtual returns (uint256) { t = t * 10 + 7; return uint256(a); }
    modifier tag() virtual { t = t * 10 + 8; _; }
    function tagged() public tag returns (uint256) { return t; }
    function priv() private pure returns (uint256) { return 100; }
    function callPrivX() public pure returns (uint256) { return priv(); }
}
contract Y is X {
    function f() public virtual override returns (uint256) { t = t * 10 + 2; return super.f() + 20; }
    function over(uint256 a) public virtual override returns (uint256) { t = t * 10 + 9; return super.over(a) + 1000; }
    function callPrivY() public pure returns (uint256) { return callPrivX() + 1; }
}
contract Z is X {
    function f() public virtual override returns (uint256) { t = t * 10 + 3; return super.f() + 300; }
    modifier tag() virtual override { t = t * 10 + 4; _; t = t * 10 + 4; }
}
contract InheritanceSuperAndOverloads is Y, Z, IG {
    uint256 public override(X, IG) g = 77;
    mapping(uint256 => uint256) public override h;
    function setH(uint256 k, uint256 v) public { h[k] = v; }
    function f() public override(Y, Z) returns (uint256) { t = t * 10 + 4; return super.f() + 4000; }
    function direct() public returns (uint256) { return Y.f() * 100000 + X.f(); }
    function viaZ() public returns (uint256) { return Z.f(); }
    function over(uint256 a, uint256 b) public override returns (uint256) { return X.over(a, b) + over(a) + over(bytes32(b)); }
    function over(uint256 a) public override(X, Y) returns (uint256) { t = t * 10 + 2; return super.over(a) + 20000; }
    modifier tag() override(X, Z) { t = t * 10 + 6; _; t = t * 10 + 7; }
    function internalCalls() public returns (uint256) { return f() + this_g(); }
    function this_g() internal view returns (uint256) { return g; }
}
