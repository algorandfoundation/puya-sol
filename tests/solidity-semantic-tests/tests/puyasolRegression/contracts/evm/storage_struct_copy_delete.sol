// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// Copies and deletes of a struct with packed, dynamic and nested members between a variable, a mapping and an array;
// bytes elements across the 31/32 boundary.
contract StorageStructCopyDelete {
    enum E { A, B, C }
    struct In { uint32 u; int16 s; bytes4 f; E e; bool flag; }
    struct M { uint64 a; int64 b; uint256 c; bytes d; uint128[3] e; uint256[] f; uint8 h; address own; bool flag; int24 neg; In inner; string name; bytes31 tail; }
    M ma;
    mapping(uint256 => M) mm;
    M[] ms;
    bytes bts;

    function rnd(uint256 seed, uint256 i) private pure returns (uint256) { return uint256(keccak256(abi.encode(seed, i))); }
    function build(uint256 seed, uint256 dlen, uint256 flen) private pure returns (M memory t) {
        t.a = uint64(rnd(seed, 0)); t.b = int64(int256(rnd(seed, 1))); t.c = rnd(seed, 2);
        t.d = new bytes(dlen); for (uint256 i; i < dlen; i++) t.d[i] = bytes1(uint8(rnd(seed, 100 + i)));
        t.e = [uint128(rnd(seed, 3)), uint128(rnd(seed, 4)), uint128(rnd(seed, 5))];
        t.f = new uint256[](flen); for (uint256 i; i < flen; i++) t.f[i] = rnd(seed, 200 + i);
        t.h = uint8(rnd(seed, 6)); t.own = address(uint160(rnd(seed, 7))); t.flag = rnd(seed, 8) % 2 == 1; t.neg = int24(int256(rnd(seed, 9)));
        t.inner = In(uint32(rnd(seed, 10)), int16(int256(rnd(seed, 11))), bytes4(bytes32(rnd(seed, 12))), E(rnd(seed, 13) % 3), rnd(seed, 14) % 2 == 0);
        t.name = dlen % 2 == 0 ? "a short name" : "a name that is definitely longer than thirty-one bytes";
        t.tail = bytes31(bytes32(rnd(seed, 15)));
    }
    function h(M memory t) private pure returns (bytes32) {
        bytes32 x = keccak256(abi.encode(t.a, t.b, t.c, t.d, t.e, t.f, t.h, t.own));
        bytes32 y = keccak256(abi.encode(t.flag, t.neg, t.inner.u, t.inner.s, t.inner.f, uint8(t.inner.e), t.inner.flag));
        return keccak256(abi.encode(x, y, t.name, t.tail));
    }
    function setMM(uint256 k, uint256 seed, uint256 dlen, uint256 flen) external { mm[k] = build(seed, dlen, flen); }
    function setMa(uint256 seed, uint256 dlen, uint256 flen) external { ma = build(seed, dlen, flen); }
    function hashMM(uint256 k) external view returns (bytes32) { return h(mm[k]); }
    function hashMa() external view returns (bytes32) { return h(ma); }
    function copyMM(uint256 to, uint256 from) external { mm[to] = mm[from]; }
    function toDeclared(uint256 from) external { ma = mm[from]; }
    function fromDeclared(uint256 to) external { mm[to] = ma; }
    function delMM(uint256 k) external { delete mm[k]; }
    function delMa() external { delete ma; }
    function pushMs(uint256 seed, uint256 dlen, uint256 flen) external { ms.push(build(seed, dlen, flen)); }
    function pushCopy(uint256 from) external { ms.push(mm[from]); }
    function popMs() external { ms.pop(); }
    function hashMs(uint256 i) external view returns (bytes32, uint256) { return (h(ms[i]), ms.length); }
    function fields(uint256 k) external view returns (uint64, int64, uint8, address, bool, int24) {
        M storage s = mm[k];
        return (s.a, s.b, s.h, s.own, s.flag, s.neg);
    }
    function fields2(uint256 k) external view returns (uint32, int16, bytes4, E, bool, bytes31) {
        M storage s = mm[k];
        return (s.inner.u, s.inner.s, s.inner.f, s.inner.e, s.inner.flag, s.tail);
    }
    function tweak(uint256 k) external {
        M storage s = mm[k];
        s.b = -5; s.neg = -7; s.inner.s = -2; s.inner.e = E.C; s.flag = !s.flag; s.e[1] = 42; s.f.push(11); s.d.push(0x7f); s.h += 1;
    }
    // raw words of mm[k]'s head (13 words), as solc lays them out
    function raw(uint256 k, uint256 n) external view returns (bytes32 d) {
        M storage s = mm[k]; uint256 base; assembly { base := s.slot }
        for (uint256 i; i < n; i++) { uint256 v; assembly { v := sload(add(base, i)) } d = keccak256(abi.encode(d, v)); }
    }
    // bytes element operations across the 31/32 boundary
    function bpush(uint256 n, uint8 start) external { for (uint256 i; i < n; i++) bts.push(bytes1(uint8(start + i))); }
    function bpop(uint256 n) external { for (uint256 i; i < n; i++) bts.pop(); }
    function bpushRef(bytes1 v) external { bts.push() = v; }
    function bset(uint256 i, bytes1 v) external { bts[i] = v; }
    function bget() external view returns (bytes memory, uint256, bytes32 w0, bytes32 w1) {
        uint256 s; assembly { s := bts.slot w0 := sload(s) mstore(0, s) w1 := sload(keccak256(0, 0x20)) }
        return (bts, bts.length, w0, w1);
    }
}
