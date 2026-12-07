// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// sload and sstore on the slots of packed variables, arrays, mappings, structs, bytes and transient variables, beside
// their typed accesses.
contract YulStorageSlotWords {
    uint128 a; uint64 b; uint32 c; bool d;          // slot 0: a@0 b@16 c@24 d@28
    address e; uint8 f; int16 g;                    // slot 1: e@0 f@20 g@21
    uint256[] arr;                                  // slot 2
    mapping(uint256 => uint256) m;                  // slot 3
    struct P { uint256 x; uint128 y; uint128 z; }
    P p;                                            // slots 4,5
    bytes bs;                                       // slot 6
    uint256 transient tv;                           // transient slot 0
    uint256 constant K = 2**64 - 1; bytes4 constant SEL = 0x12345678; int256 constant NEG = -1; bool constant T = true;
    bytes32 constant H = "abc"; address constant A = 0x00000000000000000000000000000000DeaDBeef; uint8 constant U8 = 200;
    uint256 constant BIGK = 0x360894a13ba1a3210667c828492db98dca3e2076cc3735a920a3ca505d382bbc; int8 constant NEG8 = -3;

    function init() external {
        a = 0x0102030405060708090a0b0c0d0e0f10; b = 0x1112131415161718; c = 0x191a1b1c; d = true;
        e = address(0x00112233445566778899AABbCCdDeeFf00112233); f = 0xfe; g = -2;
        arr.push(0x77); arr.push(0x88); arr.push(0x99);
        m[5] = 0x55; m[type(uint256).max] = 0x66;
        p = P(0xaa, 0xbb, 0xcc);
        bs = hex"00112233445566778899aabbccddeeff00112233445566778899aabbccddeeff0011223344";
    }
    function raw(uint256 s) external view returns (uint256 r) { assembly { r := sload(s) } }
    function coords() external pure returns (uint256[14] memory r) {
        uint256 as_; uint256 ao; uint256 cs; uint256 co; uint256 ds; uint256 do_; uint256 es; uint256 fo; uint256 go; uint256 ars; uint256 ms; uint256 ps; uint256 bss; uint256 tvs;
        assembly { as_ := a.slot ao := a.offset cs := c.slot co := c.offset ds := d.slot do_ := d.offset es := e.slot fo := f.offset go := g.offset ars := arr.slot ms := m.slot ps := p.slot bss := bs.slot tvs := tv.slot }
        r = [as_, ao, cs, co, ds, do_, es, fo, go, ars, ms, ps, bss, tvs];
    }
    function readC() external view returns (uint256 r) { assembly { r := and(shr(mul(c.offset, 8), sload(c.slot)), 0xffffffff) } }
    function readG() external view returns (uint256 r) { assembly { r := signextend(1, shr(mul(g.offset, 8), sload(g.slot))) } }
    function writeC(uint256 v) external returns (uint256 r) {
        assembly { let w := sload(c.slot) let sh := mul(c.offset, 8) w := or(and(w, not(shl(sh, 0xffffffff))), shl(sh, and(v, 0xffffffff))) sstore(c.slot, w) }
        r = uint256(c) + uint256(a) + uint256(b) + (d ? 1 : 0);
    }
    function mapRead(uint256 k) external view returns (uint256 r) { assembly { mstore(0, k) mstore(0x20, m.slot) r := sload(keccak256(0, 0x40)) } }
    function mapWrite(uint256 k, uint256 v) external returns (uint256 r) { assembly { mstore(0, k) mstore(0x20, m.slot) sstore(keccak256(0, 0x40), v) } r = m[k]; }
    function arrRead(uint256 i) external view returns (uint256 r, uint256 n) { assembly { n := sload(arr.slot) mstore(0, arr.slot) r := sload(add(keccak256(0, 0x20), i)) } }
    function arrForge(uint256 n, uint256 i, uint256 v) external returns (uint256 r, uint256 l) {
        assembly { sstore(arr.slot, n) mstore(0, arr.slot) sstore(add(keccak256(0, 0x20), i), v) }
        r = arr[i]; l = arr.length;
    }
    function ptrRead() external view returns (uint256 r) { P storage q = p; assembly { r := add(sload(q.slot), sload(add(q.slot, 1))) } }
    function repoint(uint256 s) external view returns (uint256 r) { P storage q = p; assembly { q.slot := s } r = q.x * 1000 + q.y; }
    function ptrOff() external view returns (uint256 r) { P storage q; assembly { q.slot := 4 r := add(mul(q.slot, 100), q.offset) } r += q.x; }
    function bytesRaw() external view returns (uint256 w, uint256 d0, uint256 d1) { assembly { w := sload(bs.slot) mstore(0, bs.slot) let dp := keccak256(0, 0x20) d0 := sload(dp) d1 := sload(add(dp, 1)) } }
    function rawWrite(uint256 s, uint256 v) external returns (uint256 r) { assembly { sstore(s, v) r := sload(s) } }
    function typed() external view returns (uint256 r) { r = uint256(a) ^ uint256(b) ^ uint256(c) ^ uint256(uint160(e)) ^ uint256(f) ^ uint256(uint16(g)) ^ p.x ^ p.y ^ p.z ^ arr.length ^ bs.length; }
    function tl(uint256 s, uint256 v) external returns (uint256 r, uint256 q, uint256 t) { assembly { tstore(s, v) r := tload(s) q := tload(add(s, 1)) tstore(tv.slot, 7) } t = tv; }
    function consts() external pure returns (uint256 a_, uint256 b_, uint256 c_, uint256 d_, uint256 e_, uint256 f_, uint256 g_, uint256 h_, uint256 i_) {
        assembly { a_ := K b_ := SEL c_ := NEG d_ := T e_ := H f_ := A g_ := U8 h_ := BIGK i_ := NEG8 }
    }
    function constSlot() external returns (uint256 r) { assembly { sstore(BIGK, 0x1234) r := sload(BIGK) let s := BIGK sstore(add(s, 1), 0x5678) r := add(r, sload(add(BIGK, 1))) } }
}
