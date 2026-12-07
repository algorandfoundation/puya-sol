// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// Assignments and lvalues: an index whose expression re-points its base, argument order beside a mutating argument,
// inline arrays, delete on every kind of target, increments on mapping entries, members and narrow state variables,
// bytes element writes, chained and compound assignments used as values.
contract AssignmentAndLvalueForms {
    struct S { uint256 x; uint64 y; }
    uint256[] st;
    mapping(uint256 => uint256) m;
    S ss;
    bytes sb;
    uint8 small;
    int8 sneg;

    // --- in-expression rebinding of a memory aggregate used as base / argument
    function idxRebind(uint256[] memory v, uint256[] memory w) external pure returns (uint256) {
        return v[(v = w).length - 1];
    }
    function pair(uint256[] memory a, uint256[] memory b) internal pure returns (uint256, uint256) { return (a[0], b[0]); }
    function argRebind(uint256[] memory v, uint256[] memory w) external pure returns (uint256, uint256) {
        return pair(v, v = w);
    }
    function structRebind(S memory s, S memory t) external pure returns (uint256, uint256) {
        return (s.x, (s = t).x);
    }
    function idxStructRebind(uint256[] memory v, uint256[] memory w) external pure returns (uint256, uint256) {
        uint256 a = v[0] + (v = w)[0];
        return (a, v[0]);
    }

    // --- storage argument + later argument that mutates it
    function pushIt() internal returns (uint256) { st.push(99); return st.length; }
    function lenOf(uint256[] memory a, uint256 n) internal pure returns (uint256, uint256) { return (a.length, n); }
    function argOrder() external returns (uint256, uint256) { delete st; st.push(1); return lenOf(st, pushIt()); }
    function tupOrder() external returns (uint256[] memory, uint256) { delete st; st.push(1); return (st, pushIt()); }
    function bumpS() internal returns (uint256) { ss.x += 5; return ss.x; }
    function structArg(S memory s, uint256 n) internal pure returns (uint256, uint256) { return (s.x, n); }
    function structOrder() external returns (uint256, uint256) { ss.x = 1; return structArg(ss, bumpS()); }

    // --- inline arrays
    function inl1() external pure returns (uint8[3] memory, int8[2] memory, uint256[2] memory) { return ([1, 2, 3], [int8(1), -1], [uint256(1), 2]); }
    function inl2() external pure returns (string[2] memory, uint8[2][2] memory, uint256) { return (["a", "bc"], [[1, 2], [3, 4]], [1, 2, 3].length); }
    function inl3(uint256 i) external pure returns (uint256) { return [uint256(10), 20, 30][i]; }

    // --- delete forms
    function del1(uint256[] memory v, S memory s) external pure returns (uint256, uint256, uint256, uint64) {
        uint256 n = v.length; delete v; delete s.x; return (n, v.length, s.x, s.y);
    }
    function del2(uint256[] memory v) external pure returns (uint256[] memory) { delete v[1]; return v; }
    function del3() external returns (uint256, uint256, uint256, uint64) {
        delete st; st.push(1); st.push(2); m[7] = 9; ss = S(3, 4);
        delete st[0]; delete m[7]; delete ss.y;
        return (st[0] + st[1] * 10, m[7], ss.x, ss.y);
    }
    function del4(bytes memory b, string memory s, bool f, int8 i) external pure returns (uint256, uint256, bool, int8) {
        delete b; delete s; delete f; delete i; return (b.length, bytes(s).length, f, i);
    }

    // --- inc/dec on lvalues
    function inc1(uint256 k) external returns (uint256, uint256, uint256) { m[k] = 5; uint256 a = m[k]++; uint256 b = ++m[k]; return (a, b, m[k]); }
    function inc2() external returns (uint256, uint64, uint256) { ss = S(1, 2); ss.x++; --ss.y; uint256 r = ss.x--; return (ss.x, ss.y, r); }
    function inc3(uint256[] memory v) external pure returns (uint256[] memory, uint256) { uint256 i = 0; v[i++]++; ++v[i]; return (v, i); }
    function inc4(uint8 s0) external returns (uint8) { small = s0; small++; return small; }
    function inc5(int8 s0) external returns (int8) { sneg = s0; sneg--; return sneg; }
    function inc6(uint8 s0) external returns (uint8) { small = s0; unchecked { small++; } return small; }
    function inc7() external returns (uint256, uint256) { delete st; st.push(4); st.push(6); uint256 i = 0; st[i++] += st[i++]; return (st[0], st[1]); }

    // --- bytes element writes
    function by1(bytes memory b, uint256 i) external pure returns (bytes memory) { b[i] = 0x41; b[0] |= 0x80; b[1] ^= b[0]; return b; }
    function by2(uint256 i) external returns (bytes memory) { sb = hex"000102030405"; sb[i] = 0x7f; sb[0] |= 0x80; return sb; }

    // --- chained / compound-as-value assignments
    function ch1(uint8 c) external returns (uint256, uint8, uint256) { uint256 a; uint8 b; a = b = c; m[1] = a = 7; return (a, b, m[1]); }
    function ch2(uint256 c) external returns (uint256, uint256) { uint256 a = 1; m[2] = 10; a = m[2] += c; return (a, m[2]); }
    function ch3(uint256 c) external pure returns (uint256, uint256) { uint256 a = 2; uint256 b = (a += c) * (a *= 2); return (a, b); }
}
