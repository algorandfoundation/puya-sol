// SPDX-License-Identifier: MIT
pragma solidity ^0.8.28;

// Packed transient variables beside tload and tstore on their slots, and an enum whose storage word has dirty upper
// bits.
contract TransientPackedWords {
    enum E { A, B, C }
    uint128 transient ta; uint64 transient tb; bool transient tc; int32 transient td;   // one word
    address transient te; bytes4 transient tg; E transient tenum;                         // one word
    uint256 transient tf;
    int256 transient ti;
    E e; uint8 pad;
    uint256 persisted;

    function rnd(uint256 seed, uint256 i) private pure returns (uint256) { return uint256(keccak256(abi.encode(seed, i))); }
    function readAll() private view returns (bytes32) {
        uint256 w0; uint256 w1; uint256 w2; uint256 w3;
        assembly { w0 := tload(0) w1 := tload(1) w2 := tload(2) w3 := tload(3) }
        return keccak256(abi.encode(ta, tb, tc, td, te, tg, uint8(tenum), tf, ti, w0, w1, w2, w3));
    }
    function w(uint256 seed) external returns (bytes32 a, bytes32 b) {
        a = readAll();
        ta = uint128(rnd(seed, 0)); tb = uint64(rnd(seed, 1)); tc = rnd(seed, 2) % 2 == 1; td = int32(int256(rnd(seed, 3)));
        te = address(uint160(rnd(seed, 4))); tg = bytes4(bytes32(rnd(seed, 5))); tenum = E(rnd(seed, 6) % 3);
        tf = rnd(seed, 7); ti = -int256(rnd(seed, 8) >> 2);
        persisted += 1;
        b = readAll();
    }
    function r() external view returns (bytes32, uint256) { return (readAll(), persisted); }
    function raw(uint256 slot, uint256 v) external returns (uint256 a, uint256 b) { assembly { a := tload(slot) tstore(slot, v) b := tload(slot) } }
    function rawSeq(uint256 slot) external returns (uint256 a, uint256 b, uint256 c, uint256 d) {
        assembly { tstore(slot, 0) a := tload(slot) tstore(slot, 9) b := tload(slot) tstore(slot, 0) c := tload(slot) tstore(add(slot, 1), 4) d := tload(add(slot, 1)) }
    }
    function incr() external returns (uint256, int256) { tf += 1; tf += 1; ti -= 3; td -= 1; return (tf, ti + td); }
    function del() external returns (uint256, uint256, bool, int256) { ta = 5; tb = 7; tc = true; td = -9; delete ta; delete tc; return (ta, tb, tc, td); }
    function many(uint256 n) external returns (uint256 s) {
        for (uint256 i; i < n; i++) { assembly { tstore(add(1000, i), add(i, 1)) } }
        for (uint256 i; i < n; i++) { uint256 v; assembly { v := tload(add(1000, i)) } s += v; }
    }
    function g() internal returns (uint64) { tc = true; td = -1; return 3; }
    function order() external returns (uint256, uint256, bool, int256) { ta = 1; tb = g(); return (ta, tb, tc, td); }
    // dirty enum word in persistent storage
    function setRawE(uint256 v) external { assembly { sstore(e.slot, v) } }
    function getE() external view returns (uint8) { return uint8(e); }
    function copyE() external returns (uint8) { E x = e; return uint8(x); }
    function cmpE() external view returns (bool) { return e == E.A; }
    function getPad() external view returns (uint8) { return pad; }
}
