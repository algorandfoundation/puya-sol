// SPDX-License-Identifier: MIT

pragma solidity ^0.8.20;



// Storage repros (values: legacy solc on py-evm).

// Literal keys compared by spelling only (`1` vs `1 ether`).
contract LoopLiteralKeys {
    mapping(uint256 => uint256[]) m;
    function fill() external {
        m[1].push(1); m[1].push(2);
        m[1 ether].push(100); m[1 ether].push(200); m[1 ether].push(300);
    }
    function sumView() external view returns (uint256 s) {
        for (uint256 i = 0; i < 2; i++) s += m[1][i] * 1000 + m[1 ether][i];
    }
    function sumMut() external returns (uint256 s) {
        for (uint256 i = 0; i < 2; i++) s += m[1][i] * 1000 + m[1 ether][i];
    }
    function lenView() external view returns (uint256 s) {
        for (uint256 i = 0; i < m[1 ether].length; i++) s += m[1][0] + m[1 ether][i];
    }
}
// Modifier with a loop around `_`, applied twice with different keys.
contract LoopModifier {
    mapping(uint256 => uint256[]) m;
    uint256 public total;
    function fill() external { m[1].push(1); m[1].push(2); m[2].push(10); m[2].push(20); }
    modifier each(uint256 k) {
        for (uint256 i = 0; i < m[k].length; i++) { total += m[k][i]; _; }
    }
    function run() external each(1) each(2) { total += 1000; }
}

// Literal key spellings that collide after concatenation.
contract LoopStringKeys {
    mapping(string => mapping(string => uint256[])) mm;
    function fill() external {
        mm["a]['b"]["c"].push(1); mm["a]['b"]["c"].push(2);
        mm["a"]["b]['c"].push(10); mm["a"]["b]['c"].push(20);
    }
    function sum() external view returns (uint256 s) {
        for (uint256 i = 0; i < 2; i++) s += mm["a]['b"]["c"][i] * 100 + mm["a"]["b]['c"][i];
    }
}

contract TupleIndexRebind {
    uint256[] arr;
    mapping(uint256 => uint256[]) m;
    constructor() { for (uint256 j = 0; j < 8; j++) { arr.push(0); m[1].push(0); } }
    function t1(uint256 i) external returns (uint256, uint256) { (arr[i], i) = (5, 7); return (arr[2], arr[7]); }
    function t2(uint256 i) external returns (uint256, uint256) { (i, arr[i]) = (6, 9); return (arr[3], arr[6]); }
    function t3(uint256 i) external returns (uint256, uint256) { (m[1][i], i) = (4, 5); return (m[1][1], m[1][5]); }
    function t4(uint256 i) external returns (uint256, uint256) { arr[i] += (i = i + 3); return (arr[1], arr[4]); }
    function t5(uint256 i) external returns (uint256, uint256) { uint256 old = i; arr[i++] += 10; return (arr[old], arr[i]); }
}

// Assembly constant slot inside a struct member's dynamic-array data.
contract StructArrayData {
    struct S { uint256 x; uint256[] a; }
    S s;
    function fill() external { s.a.push(10); s.a.push(11); s.a.push(12); }
    function asmRead() external view returns (uint256 v) {
        assembly { v := sload(add(0xb10e2d527612073b26eecdfd717e6a320cf44b4afac2b0732d9fcbe2b7fa0cf6, 1)) }
    }
    function asmWrite(uint256 w) external {
        assembly { sstore(add(0xb10e2d527612073b26eecdfd717e6a320cf44b4afac2b0732d9fcbe2b7fa0cf6, 2), w) }
    }
    function typed(uint256 i) external view returns (uint256) { return s.a[i]; }
}
// Same via a Solidity constant with a hex preimage, re-pointed.
contract RepointIntoData {
    struct S { uint256 x; uint256[] a; }
    struct W { uint256 v; }
    bytes32 constant D1 = bytes32(uint256(keccak256(hex"0000000000000000000000000000000000000000000000000000000000000001")) + 1);
    S s;
    function at(bytes32 p) internal pure returns (W storage w) { assembly { w.slot := p } }
    function fill() external { s.a.push(10); s.a.push(11); s.a.push(12); }
    function viaPtr() external view returns (uint256) { return at(D1).v; }
    function writePtr(uint256 w) external { at(D1).v = w; }
    function typed(uint256 i) external view returns (uint256) { return s.a[i]; }
}
// Fixed array of dynamic arrays: data of x[0] at keccak(0).
contract FixedOfDynamic {
    uint256[][2] x;
    function fill() external { x[0].push(20); x[0].push(21); }
    function asmRead() external view returns (uint256 v) {
        assembly { v := sload(0x290decd9548b62a8d60345a988386fc84ba6bc95484008f6362f93160ef3e564) }
    }
    function typed(uint256 i) external view returns (uint256) { return x[0][i]; }
}

// A re-point through a constant argument near 2^256 wraps into slot 0.
contract WrapRepoint {
    uint256 public y = 42;
    function at(bytes32 s) internal pure returns (uint256[10] storage x) { assembly { x.slot := s } }
    function set() external { at(bytes32(type(uint256).max - 4))[6] = 7; }
    function get() external view returns (uint256, uint256) { return (at(bytes32(type(uint256).max - 4))[5], y); }
}

// The same wrap through `~` (folded, so the layout check sees it).
contract WrapRepointNot {
    uint256 public y = 42;
    function at(bytes32 s) internal pure returns (uint256[10] storage x) { assembly { x.slot := s } }
    function set() external { at(bytes32(~uint256(4)))[6] = 7; }
    function get() external view returns (uint256, uint256) { return (at(bytes32(~uint256(4)))[5], y); }
}

// ERC-7201 location formula as a slot argument: folds, keeps anchor boxes.
contract Erc7201 {
    struct Main { uint256 a; uint256[] list; }
    bytes32 constant LOC = keccak256(abi.encode(uint256(keccak256("example.main")) - 1)) & ~bytes32(uint256(0xff));
    uint256 public y = 42;
    function at(bytes32 s) internal pure returns (Main storage $) { assembly { $.slot := s } }
    function put(uint256 v) external { at(LOC).a += v; at(LOC).list.push(v); }
    function get() external view returns (uint256, uint256, uint256) { Main storage m = at(LOC); return (m.a, m.list.length, y); }
}
