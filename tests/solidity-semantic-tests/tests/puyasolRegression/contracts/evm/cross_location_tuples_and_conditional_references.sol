// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// Tuples that copy between storage and memory, storage pointers re-pointed in a tuple, reference members as tuple
// targets; push() = v for structs, nested arrays, strings and bytes; conditional storage, calldata and memory
// references as bases; members and indexes of call results.
contract CrossLocationTuplesAndConditionalReferences {
    struct In { uint256 x; uint256[] arr; }
    struct F { uint256 x; uint64 y; }
    uint256[] stA; uint256[] stB;
    In[] ins; F fa; F fb;
    uint256[][] st2d; string[] strs; bytes sb;
    mapping(uint256 => uint256) m1; mapping(uint256 => uint256) m2;
    string stStr;

    function seed() public { delete stA; delete stB; stA.push(1); stA.push(2); stB.push(7); fa = F(3, 4); fb = F(5, 6); stStr = "stored"; }
    function mk(uint256 n) internal pure returns (uint256[] memory r) { r = new uint256[](n); for (uint256 i = 0; i < n; i++) r[i] = i + 10; }
    function two() internal pure returns (uint256[] memory, uint256) { return (mk(3), 5); }

    // (A) tuple assignments across locations
    function ta1() external returns (uint256, uint256, uint256) { seed(); uint256[] memory a; uint256 x; (a, x) = (stA, 1); stA[0] = 99; return (a.length, a[0], x); }
    function ta2() external returns (uint256, uint256, uint256) { seed(); uint256[] memory a = mk(3); uint256 x; (stB, x) = (a, 2); a[0] = 77; return (stB.length, stB[0], x); }
    function ta3() external returns (uint256, uint256) { seed(); F storage p = fa; uint256 x; (p, x) = (fb, 8); p.x = x; return (fa.x, fb.x); }
    function ta4() external pure returns (uint256, uint256, uint256) { uint256[] memory a; uint256 n; (a, n) = two(); a[0] = 1; return (a.length, a[0] + a[1], n); }
    function ta5() external pure returns (uint256, uint256, uint256) { In memory s = In(1, mk(2)); uint256[] memory o = mk(4); (s.arr, s.x) = (o, 5); o[0] = 42; return (s.arr.length, s.arr[0], s.x); }
    function ta6() external pure returns (uint256, uint256, uint256) { uint256[][] memory g = new uint256[][](2); uint256[] memory p = mk(1); uint256[] memory q = mk(2); (g[0], g[1]) = (q, p); p[0] = 1; return (g[0].length, g[1].length, g[1][0]); }
    function ta7() external pure returns (uint256, uint256, uint256) { uint256 a; uint256 b; uint256 c; (a, (b, ), c) = (1, (2, 3), 4); return (a, b, c); }
    function ta8() external returns (uint256, uint64, uint256) { seed(); F memory f; uint256[] memory a; (f, a) = (fa, stA); fa.x = 0; return (f.x, f.y, a[1]); }
    function ta9() external pure returns (uint256, bytes memory, string memory) { uint256 a; bytes memory b; string memory s; uint8 u = 9; (a, b, s) = (u, "lit", "str"); return (a, b, s); }
    function ta10() external returns (uint256, uint256, uint256) { seed(); (stA, stB) = (mk(3), stA); return (stA.length, stB.length, stB[0]); }

    // (C) push forms
    function pu1() external returns (uint256, uint256, uint256) { delete ins; ins.push() = In(4, mk(2)); ins.push().x = 6; ins[1].arr.push() = 7; return (ins.length, ins[0].arr[1], ins[1].arr[0] + ins[1].x + ins[0].x); }
    function pu2() external returns (uint256, uint256, uint256) { delete st2d; st2d.push() = mk(3); st2d.push().push(5); st2d.push(); return (st2d.length, st2d[0][2], st2d[1][0] + st2d[2].length); }
    function pu3() external returns (uint256, string memory, bytes memory) { delete strs; delete sb; strs.push() = "abc"; strs.push(); sb.push() = 0x41; sb.push(0x42); sb.push(); return (strs.length, strs[0], sb); }
    function pu4() external returns (uint256, uint256, uint256) { delete stA; stA.push() += 3; stA.push()++; uint256 v = stA.push() = 9; return (stA.length, stA[0] * 100 + stA[1] * 10 + stA[2], v); }

    // (D) conditional references
    function cr1(bool c) external returns (uint256, uint256) { seed(); (c ? stA : stB).push(50); (c ? stA : stB)[0] = 60; return (stA.length * 100 + stA[0], stB.length * 100 + stB[0]); }
    function cr2(bool c) external returns (uint256, uint256) { m1[1] = 1; m2[1] = 2; (c ? m1 : m2)[1] += 10; return (m1[1], m2[1]); }
    function cr3(bool c) external returns (uint256, uint256) { seed(); (c ? fa : fb).x = 9; F storage p = c ? fa : fb; p.y = 1; return (fa.x * 10 + fa.y, fb.x * 10 + fb.y); }
    function cr4(bool c) external returns (uint256, uint256) { seed(); uint256[] memory a = c ? stA : stB; stA[0] = 0; return (a.length, a[0]); }
    function cr5(bool c, uint256[] calldata cd) external returns (uint256, uint256, uint256) { seed(); uint256[] memory mm = mk(1); uint256[] memory a = c ? cd : mm; uint256[] memory b = c ? stA : mm; return (a.length, b.length, (c ? stA : stB).length); }
    function cr6(bool c) external returns (string memory, uint256) { seed(); string memory s = c ? "abc" : stStr; return (s, bytes(c ? stStr : "x").length); }

    // (E) access on temporaries
    function tm1(uint256 i) external pure returns (uint256, uint256, uint256) { return (mk(3)[i], mk(4).length, new uint256[](3)[1]); }
    function tm2() external pure returns (uint256, uint64, bytes1, uint256) { return (F(1, 2).x, F({y: 3, x: 4}).y, bytes("abc")[1], bytes("hello").length); }
    function tm3() external pure returns (uint256) { mk(3)[0] = 5; uint256[] memory a = mk(2); (a)[1] = 9; return a[1]; }
    function tm4(bytes memory d) external pure returns (uint256, uint256) { uint256 a = abi.decode(d, (uint256[]))[1]; (uint256[] memory x, uint256 y) = abi.decode(d, (uint256[], uint256)); return (a, x.length + y); }
}
