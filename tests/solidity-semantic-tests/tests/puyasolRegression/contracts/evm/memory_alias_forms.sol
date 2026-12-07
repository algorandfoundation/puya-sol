// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// Memory aliases through locals, struct members, nested arrays, arrays of structs and conditionals; re-pointing after
// aliasing; delete of an alias and through one; callee mutation, returned references, static arrays, bytes over a
// string, tuple swaps of references, parameter aliases.
contract MemoryAliasForms {
    struct S { uint256 x; uint256[] arr; }
    struct F { uint256 x; uint64 y; }
    function modify(uint256[] memory v) internal pure { v[0] = 42; }
    function ret(uint256[] memory v) internal pure returns (uint256[] memory) { return v; }

    function al1() external pure returns (uint256, uint256) { uint256[] memory a = new uint256[](3); uint256[] memory b = a; b[0] = 7; return (a[0], b[0]); }
    function al2() external pure returns (uint256) { S memory s; s.arr = new uint256[](2); uint256[] memory t = s.arr; t[1] = 5; return s.arr[1]; }
    function al3() external pure returns (uint256, uint256, uint256, uint256) { uint256[][] memory m = new uint256[][](2); uint256[] memory r = new uint256[](2); m[0] = r; m[1] = r; r[0] = 9; m[1][1] = 4; return (m[0][0], m[1][0], m[0][1], r[1]); }
    function al4() external pure returns (uint256, uint256, uint256) { F[] memory ss = new F[](2); F memory t = ss[0]; t.x = 3; ss[1] = t; ss[1].x = 8; return (ss[0].x, ss[1].x, t.x); }
    function al5(bool c) external pure returns (uint256, uint256) { uint256[] memory a = new uint256[](1); uint256[] memory b = new uint256[](1); (c ? a : b)[0] = 5; return (a[0], b[0]); }
    function al6() external pure returns (uint256, uint256) { uint256[] memory a = new uint256[](2); uint256[] memory b = a; a = new uint256[](2); a[0] = 1; b[0] = 2; return (a[0], b[0]); }
    function al7() external pure returns (uint256, uint256, uint256, uint256) { S memory s = S(1, new uint256[](1)); S memory t = s; delete t; return (s.x, t.x, s.arr.length, t.arr.length); }
    function al8() external pure returns (uint256, uint256) { S memory s = S(1, new uint256[](1)); S memory t = s; delete t.x; delete t.arr; return (s.x, s.arr.length); }
    function al9() external pure returns (uint256) { uint256[] memory a = new uint256[](1); modify(a); return a[0]; }
    function al10() external pure returns (uint256) { uint256[] memory a = new uint256[](1); uint256[] memory b = ret(a); b[0] = 3; return a[0]; }
    function al11() external pure returns (uint256) { uint256[2] memory f; uint256[2] memory g = f; g[1] = 6; return f[1]; }
    function al12() external pure returns (bytes memory) { bytes memory x = new bytes(2); bytes memory y = x; y[0] = 0x41; return x; }
    function al13() external pure returns (string memory) { string memory s = "abc"; bytes memory b = bytes(s); b[0] = "X"; return s; }
    function al14() external pure returns (uint256, uint256) { uint256[] memory a = new uint256[](2); uint256[] memory b; (a[0], b) = (5, a); b[1] = 6; return (a[0], a[1]); }
    function al15() external pure returns (uint256, uint256) { F memory s; F memory t; (s, t) = (t, s); s.x = 1; return (s.x, t.x); }
    function al16() external pure returns (uint256) { F memory s; F memory t = s; (s.x, t.x) = (1, 2); return s.x; }
    function al17(uint256[] memory p) external pure returns (uint256) { uint256[] memory q = p; q[0] = 9; return p[0]; }
    function al18() external pure returns (uint256, uint256) { uint256[] memory a = new uint256[](1); uint256[] memory b = new uint256[](1); a = b = new uint256[](3); a[2] = 5; return (a.length, b[2]); }
    function al19() external pure returns (uint256, uint256, uint256) { S memory s = S(1, new uint256[](2)); uint256[] memory arr = s.arr; s.arr = new uint256[](5); arr[0] = 7; return (s.arr.length, s.arr[0], arr[0]); }
    function al20() external pure returns (uint256, uint256, uint256, uint256) { uint256[][] memory m = new uint256[][](2); m[0] = new uint256[](1); m[1] = m[0]; m[0] = new uint256[](2); m[1][0] = 3; return (m[0].length, m[1].length, m[0][0], m[1][0]); }
    function al21(F memory p) external pure returns (uint256, uint64) { F memory q = p; q.y += 1; F[] memory fs = new F[](1); fs[0] = p; fs[0].x = 77; return (p.x, q.y); }
    function al22(bool c) external pure returns (uint256, uint256) { F memory a = F(1, 2); F memory b = F(3, 4); F memory r = c ? a : b; r.x = 9; return (a.x, b.x); }
    function al23() external pure returns (uint256, uint256) { F memory a = F(1, 2); F memory b = a; b = F(5, 6); return (a.x, b.x); }
    function al24() external pure returns (uint256) { uint256[] memory a = new uint256[](2); uint256[] memory b = new uint256[](2); uint256 i = 0; (i == 0 ? a : b)[i++] = 5; return a[0] + b[0] * 10 + i * 100; }
    function al25(uint256[] memory p, uint256[] memory q) external pure returns (uint256, uint256) { uint256[] memory t = p; p = q; q = t; p[0] = 100; return (p[0], q[0]); }
    function al26() external pure returns (uint256, uint256) { uint256[3] memory a = [uint256(1), 2, 3]; uint256[3] memory b = a; b[0] = 9; uint256[] memory d = new uint256[](1); d[0] = a[0]; return (a[0], d[0]); }
    function al27(string memory s) external pure returns (string memory, uint256) { bytes memory b = bytes(s); if (b.length > 0) b[b.length - 1] = "!"; return (s, b.length); }
    function al28() external pure returns (uint256, uint256) { S[] memory ss = new S[](2); ss[0].arr = new uint256[](2); ss[1] = ss[0]; ss[1].arr[1] = 4; ss[1].x = 2; return (ss[0].arr[1], ss[0].x); }
}
