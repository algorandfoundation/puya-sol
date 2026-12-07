// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// Copies, shrinks and deletes of uint256[], uint24[], uint256[70] and int40[5][] in storage, with the raw words past a
// shortened length.
contract StorageArrayCopyShrink {
    uint256[] big1; uint256[] big2;
    uint24[] p1; uint24[] p2;
    uint256[70] f1; uint256[70] f2;
    int40[5][] q1; int40[5][] q2;       // element packs 5 lanes in one word

    function mix(uint256 d, uint256 v) private pure returns (uint256) { unchecked { return d * 1000003 + v + 1; } }
    function rnd(uint256 seed, uint256 i) private pure returns (uint256) { return uint256(keccak256(abi.encode(seed, i))); }

    // ---- uint256[] ----
    function fillBig(uint256 n, uint256 seed) external { uint256[] memory t = new uint256[](n); for (uint256 i; i < n; i++) t[i] = rnd(seed, i); big1 = t; }
    function copyBig() external { big2 = big1; }
    function memBig() external { uint256[] memory t = big1; if (t.length > 0) t[0] = 99; big2 = t; }
    function popBig(uint256 k) external { for (uint256 i; i < k; i++) big1.pop(); }
    function delBig2() external { delete big2; }
    function digBig(bool second) external view returns (uint256 d, uint256 n) {
        uint256[] storage a = second ? big2 : big1; n = a.length;
        for (uint256 i; i < n; i++) d = mix(d, a[i]);
    }
    // raw data words of big2 past its length (must be zero after a shrink)
    function rawBig2(uint256 from, uint256 to) external view returns (uint256 d) {
        uint256 s; assembly { s := big2.slot } uint256 base = uint256(keccak256(abi.encode(s)));
        for (uint256 i = from; i < to; i++) { uint256 v; assembly { v := sload(add(base, i)) } d = mix(d, v); }
    }
    // ---- uint24[] (10 per word) ----
    function fillP(uint256 n, uint256 seed) external { uint24[] memory t = new uint24[](n); for (uint256 i; i < n; i++) t[i] = uint24(rnd(seed, i)); p1 = t; }
    function copyP() external { p2 = p1; }
    function memP() external { uint24[] memory t = p1; if (t.length > 1) t[1] = 7; p2 = t; }
    function digP(bool second) external view returns (uint256 d, uint256 n) {
        uint24[] storage a = second ? p2 : p1; n = a.length;
        for (uint256 i; i < n; i++) d = mix(d, a[i]);
    }
    function rawP2(uint256 from, uint256 to) external view returns (uint256 d) {
        uint256 s; assembly { s := p2.slot } uint256 base = uint256(keccak256(abi.encode(s)));
        for (uint256 i = from; i < to; i++) { uint256 v; assembly { v := sload(add(base, i)) } d = mix(d, v); }
    }
    // ---- uint256[70] ----
    function fillF(uint256 seed) external { for (uint256 i; i < 70; i++) f1[i] = rnd(seed, i); }
    function copyF() external { f2 = f1; }
    function memF() external { uint256[70] memory t = f1; t[69] = 5; f2 = t; }
    function delF2() external { delete f2; }
    function digF(bool second) external view returns (uint256 d) {
        for (uint256 i; i < 70; i++) d = mix(d, second ? f2[i] : f1[i]);
    }
    // ---- int40[5][] ----
    function fillQ(uint256 n, uint256 seed) external {
        delete q1;
        for (uint256 i; i < n; i++) { q1.push(); for (uint256 j; j < 5; j++) q1[i][j] = int40(int256(rnd(seed, i * 5 + j))); }
    }
    function copyQ() external { q2 = q1; }
    function memQ() external { int40[5][] memory t = q1; if (t.length > 0) t[0][4] = -3; q2 = t; }
    function digQ(bool second) external view returns (uint256 d, uint256 n) {
        int40[5][] storage a = second ? q2 : q1; n = a.length;
        for (uint256 i; i < n; i++) for (uint256 j; j < 5; j++) d = mix(d, uint256(int256(a[i][j])));
    }
}
