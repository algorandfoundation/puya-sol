// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// Struct fields named length, selector, balance, max, name and push; parenthesized assignment targets; library
// structs, enums and constants, file-level constants and free functions, inherited constants, immutables and super;
// conditionals between function values; nested deletes.
uint256 constant FILE_C = 7;
function freeAdd(uint256 a, uint256 b) pure returns (uint256) { return a + b; }
library L {
    struct LS { uint256 a; uint64 b; }
    enum LE { X, Y }
    uint256 internal constant LC = 3;
    function twice(uint256 a) internal pure returns (uint256) { return a * 2; }
}
contract Base {
    uint256 internal constant BC = 11;
    uint256 public immutable imm;
    constructor() { imm = 5; }
    function v() public view virtual returns (uint256) { return imm; }
}
contract MemberNamesLikeBuiltins is Base {
    struct W { uint256 length; uint256 selector; uint256 balance; uint256 max; uint256 name; uint256 push; }
    struct In { uint256 x; uint256[] arr; }
    struct Out { In inner; uint256 y; }
    W w;
    uint256[] arr;
    In[] ins;
    mapping(uint256 => mapping(uint256 => In)) mm;
    string constant SC = "abc";
    bytes32 constant HC = keccak256("x");
    error Err(uint256 a);
    event Ev(uint256 a);

    function v() public view override returns (uint256) { return super.v() + Base.BC + FILE_C + L.LC; }
    function f1() external returns (uint256) { (w.length) = 5; ((w.selector)) += 2; w.balance = w.max = w.name = 9; w.push = 1; return w.length + w.selector + w.balance + w.max + w.name + w.push; }
    function f2(W memory m) external pure returns (uint256) { m.length++; m.selector = m.length; return m.length + m.selector + m.balance + m.max + m.name + m.push; }
    function f3() external pure returns (uint256, uint64, uint8) { L.LS memory s = L.LS(1, 2); L.LS memory t = L.LS({b: 4, a: 3}); return (s.a + t.a, s.b + t.b, uint8(L.LE.Y)); }
    function f4(bool c, uint256 x) external pure returns (uint256) { return (c ? freeAdd : mulF)(x, 3); }
    function mulF(uint256 a, uint256 b) internal pure returns (uint256) { return a * b; }
    function f5() external returns (uint256) { arr.push() = 4; arr.push(); ins.push().x = 6; ins[0].arr.push() = 7; ins.push().arr.push(8); return arr.length + ins.length + ins[0].arr[0] + ins[1].arr[0]; }
    function f6() external returns (uint256) { mm[1][2].x = 5; mm[1][2].arr.push(6); delete mm[1][2].arr; delete mm[1][2]; delete ins; return mm[1][2].x; }
    function f7(int256 x) external pure returns (int256, int256) { unchecked { return (-(-x), - -x); } }
    function f8(address a) external view returns (bool, bool, bool) { return (a == 0x000000000000000000000000000000000000dEaD, a == address(0), msg.sender != address(this)); }
    function f9() external pure returns (bool, uint256, bytes1) { return (keccak256(bytes("a")) == keccak256("a"), bytes(SC).length, bytes(SC)[1]); }
    function f10() external pure returns (bytes32, bytes4, bytes32) { return (HC, Err.selector, Ev.selector); }
    function f11() external view returns (bytes4, bool) { return (this.v.selector, address(this) != address(0)); }
    function f12(uint256 block_) external view returns (uint256, uint256) { uint256 timestamp = block.timestamp; return (block_ + (timestamp > 0 ? 1 : 0), block.number > 0 ? 1 : 0); }
    function f13(Out memory o) external pure returns (uint256) { o.inner.x = 5; o.inner.arr[0] = 6; o.y += o.inner.x; return o.y + o.inner.arr[0]; }
    function f14(uint256[2][] memory m) external pure returns (uint256) { m[0][1] = 9; (m[0][0], m[1][0]) = (m[1][0], m[0][0]); return m[0][0] * 100 + m[1][0] * 10 + m[0][1]; }
    function f15(bool[] memory b, int8[] memory s, address[] memory a, bytes32[] memory h, string[] memory t) external pure returns (bool, int8, address, bytes32, string memory) {
        b[0] = !b[0]; s[0] -= 1; a[0] = address(1); h[0] ^= bytes32(uint256(1)); t[0] = "zz"; return (b[0], s[0], a[0], h[0], t[0]);
    }
    function f16() external pure returns (uint256) { uint256 x = 1; { uint256 y = x + 1; x = y; } { uint256 y = x * 3; x = y; } return x; }
    function f17(uint256 x) external pure returns (uint256 r) { r = x > 5 ? x > 10 ? 3 : 2 : 1; }
    function f18(L.LE e) external pure returns (bool, L.LE) { return (e == L.LE.Y, e == L.LE.X ? L.LE.Y : L.LE.X); }
    function f19(uint256 i) external view returns (uint256) { return (i < arr.length ? arr : arr)[i < arr.length ? i : 0]; }
}
