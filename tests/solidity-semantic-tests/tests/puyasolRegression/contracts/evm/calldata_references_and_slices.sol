// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// Calldata slices with every bound combination and their failures, slices of slices, slices as internal calldata and
// memory arguments, nested dynamic calldata arrays, calldata structs with dynamic members, re-pointed calldata
// references, lengths and out-of-range indexes, msg.data and msg.sig.
contract CalldataReferencesAndSlices {
    struct In { uint256 a; uint256[] xs; bytes b; }
    struct Flat { uint8 p; int16 q; bool r; }

    function sumC(uint256[] calldata a) internal pure returns (uint256 s) { for (uint256 i = 0; i < a.length; i++) s += a[i]; }
    function sumM(uint256[] memory a) internal pure returns (uint256 s) { for (uint256 i = 0; i < a.length; i++) s += a[i]; }

    function sl1(uint256[] calldata a, uint256 i, uint256 j) external pure returns (uint256, uint256, uint256) {
        uint256[] calldata s = a[i:j];
        return (s.length, sumC(s), s.length > 0 ? s[0] : 999);
    }
    function sl2(uint256[] calldata a, uint256 i, uint256 j, uint256 k) external pure returns (uint256) { return a[i:j][k]; }
    function sl3(uint256[] calldata a, uint256 i) external pure returns (uint256, uint256) { uint256[] calldata x = a[i:]; uint256[] calldata y = a[:i]; return (x.length, y.length); }
    function sl4(uint256[] calldata a, uint256 i, uint256 j) external pure returns (uint256[] memory) { uint256[] memory m = a[i:j]; return m; }
    function sl5(uint256[] calldata a) external pure returns (uint256) { return sumM(a[1:]) + sumC(a[1:][1:]); }
    function sl6(bytes calldata d) external pure returns (bytes4, bytes memory, uint256) { return (bytes4(d[:4]), d[4:], bytes(d[2:6]).length); }
    function sl7(bytes calldata d, uint256 i, uint256 j) external pure returns (bytes memory, bytes1) { bytes calldata s = d[i:j]; return (s, s[0]); }
    function sl8(bytes calldata d) external pure returns (uint256, uint256) { (uint256 x, uint256 y) = abi.decode(d[4:], (uint256, uint256)); return (x, y); }
    function sl9(bytes calldata d) external pure returns (bytes32) { return keccak256(d[1:]); }
    function sl10(string calldata s) external pure returns (bytes memory, uint256) { return (bytes(s)[1:3], bytes(s).length); }

    function nest1(uint256[][] calldata a, uint256 i, uint256 j) external pure returns (uint256, uint256, uint256) { return (a.length, a[i].length, a[i][j]); }
    function nest2(uint256[][] calldata a, uint256 i) external pure returns (uint256[] memory, uint256) { uint256[] calldata inner = a[i]; return (inner, sumC(inner)); }
    function nest3(uint256[2][] calldata a, uint256 i) external pure returns (uint256[2] memory, uint256) { return (a[i], a[i][1]); }
    function st1(In calldata s, uint256 i) external pure returns (uint256, uint256, uint256, bytes memory, bytes1) { return (s.a, s.xs.length, s.xs[i], s.b, s.b[0]); }
    function st2(In[] calldata ss, uint256 i, uint256 j) external pure returns (uint256, uint256, bytes memory) { In calldata s = ss[i]; return (s.a, s.xs[j], s.b); }
    function st3(Flat calldata f) external pure returns (uint8, int16, bool) { return (f.p, f.q, f.r); }
    function st4(Flat[] calldata fs, uint256 i) external pure returns (Flat memory, int16) { return (fs[i], fs[i].q); }
    function str1(string[] calldata ss, uint256 i) external pure returns (string memory, uint256) { return (ss[i], bytes(ss[i]).length); }
    function cond1(bool c, uint256[] calldata a, uint256[] calldata b) external pure returns (uint256, uint256) { uint256[] calldata s = c ? a : b; return (s.length, sumC(c ? a[1:] : b)); }
    function reb1(uint256[] calldata a, uint256[] calldata b) external pure returns (uint256, uint256) { uint256[] calldata s = a; uint256 x = s[0]; s = b; return (x, s[0]); }
    function tup1(uint256[] calldata a, uint256[] calldata b) external pure returns (uint256, uint256) { uint256[] calldata p; uint256[] calldata q; (p, q) = (b, a); return (p[0], q[0]); }
    function len1(uint256[] calldata a, bytes calldata b, string calldata s, uint256[3] calldata f) external pure returns (uint256, uint256, uint256, uint256) { return (a.length, b.length, bytes(s).length, f.length + f[2]); }
    function idx1(uint256[] calldata a, uint256 i) external pure returns (uint256) { return a[i]; }
    function byt1(bytes calldata b, uint256 i) external pure returns (bytes1) { return b[i]; }
    function msgd(uint256 x) external pure returns (bytes memory, bytes4, uint256) { x; return (msg.data[4:], msg.sig, msg.data.length); }
}
