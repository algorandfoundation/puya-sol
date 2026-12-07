// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// push and pop on storage arrays of values, structs, nested arrays and bytes (with the raw slot words beside them),
// over slots an assembly length write left dirty; new arrays of every element kind; array literals; bytes.concat and
// string.concat.
contract ArrayPushPopNewForms {
    struct S { uint256 a; uint128 b; }
    struct D { uint256 id; uint256[] xs; string name; }
    uint256[] a;
    S[] sa;
    D[] da;
    uint256[][] nested;
    uint8[] small;
    bytes bs;
    string str;
    mapping(uint256 => uint256[]) m;

    function pushDirty() external returns (uint256 r) {
        a.push(7); a.push(8);
        assembly { sstore(a.slot, 0) }
        a.push();
        r = a[0];
        a.push();
        r = r * 100 + a[1];
        delete a;
    }
    function pushDirtyStruct() external returns (uint256 r) {
        sa.push(S(5, 6));
        assembly { sstore(sa.slot, 0) }
        S storage p = sa.push();
        r = p.a * 10 + p.b;
        delete sa;
    }
    function pushDirtySmall() external returns (uint256 r) {
        small.push(1); small.push(2); small.push(3);
        assembly { sstore(small.slot, 1) }
        small.push();
        r = uint256(small[0]) * 100 + small[1];
        uint256 w;
        assembly { mstore(0, small.slot) w := sload(keccak256(0, 32)) }
        r = r * 1000000 + w;
        delete small;
    }
    function popClears() external returns (uint256 raw0, uint256 raw1, uint256 len) {
        a.push(7); a.push(8); a.pop();
        assembly { mstore(0, a.slot) let b := keccak256(0, 32) raw0 := sload(b) raw1 := sload(add(b, 1)) len := sload(a.slot) }
        delete a;
    }
    function popStructClears() external returns (uint256 raw0, uint256 raw1, uint256 raw2, uint256 raw3) {
        sa.push(S(1, 2)); sa.push(S(3, 4)); sa.pop();
        assembly { mstore(0, sa.slot) let b := keccak256(0, 32) raw0 := sload(b) raw1 := sload(add(b, 1)) raw2 := sload(add(b, 2)) raw3 := sload(add(b, 3)) }
        delete sa;
    }
    function popEmpty() external returns (uint256) { a.pop(); return 1; }
    function pushRet() external returns (uint256 r) {
        a.push() = 5; a.push(a.length); a.push(a[0] + a[1]);
        uint256[] storage p = a; p.push(9);
        m[3].push(11); m[3].push() = 12;
        r = a[0] * 100000 + a[1] * 10000 + a[2] * 1000 + a[3] * 100 + m[3][0] + m[3][1] + a.length * 10000000 + m[3].length * 1000000;
        delete a; delete m[3];
    }
    function pushStructRef() external returns (uint256 r) {
        sa.push().a = 4; sa[0].b = 5;
        S storage q = sa.push(); q.a = 6; q.b = 7;
        sa.push(S({b: 9, a: 8}));
        S memory mem = S(10, 11); sa.push(mem); mem.a = 99;
        r = sa[0].a; r = r * 100 + sa[0].b; r = r * 100 + sa[1].a; r = r * 100 + sa[1].b; r = r * 100 + sa[2].a; r = r * 100 + sa[2].b; r = r * 100 + sa[3].a; r = r * 100 + sa[3].b;
        delete sa;
    }
    function pushNested() external returns (uint256 r) {
        nested.push(); nested[0].push(3); nested[0].push(4);
        uint256[] memory mm = new uint256[](2); mm[0] = 5; mm[1] = 6;
        nested.push(mm); mm[0] = 50;
        nested.push(nested[0]); nested[0][0] = 30;
        r = nested[0][0] * 100000 + nested[0][1] * 10000 + nested[1][0] * 1000 + nested[1][1] * 100 + nested[2][0] * 10 + nested[2][1] + nested.length * 10000000;
        nested.pop();
        uint256 w;
        assembly { mstore(0, nested.slot) let b := keccak256(0, 32) w := sload(add(b, 2)) mstore(0, add(b, 2)) w := add(w, sload(keccak256(0, 32))) }
        r = r + w * 1000000000;
        delete nested;
    }
    function pushDyn() external returns (uint256 r, string memory n) {
        D storage d = da.push(); d.id = 1; d.xs.push(2); d.name = "abc";
        uint256[] memory xs = new uint256[](1); xs[0] = 7;
        da.push(D(3, xs, "a string that is longer than thirty-two bytes for sure"));
        r = da[0].id * 1000 + da[0].xs[0] * 100 + da[1].id * 10 + da[1].xs[0]; n = da[1].name;
        da.pop(); da.pop();
    }
    function bytesPush(uint256 n) external returns (bytes memory out, uint256 len, bytes32 slotWord) {
        delete bs;
        for (uint256 i = 0; i < n; i++) bs.push(bytes1(uint8(i + 1)));
        out = bs; len = bs.length;
        assembly { slotWord := sload(bs.slot) }
        delete bs;
    }
    function bytesPop(uint256 n, uint256 k) external returns (bytes memory out, bytes32 slotWord, bytes32 d0, bytes32 d1) {
        delete bs;
        for (uint256 i = 0; i < n; i++) bs.push(bytes1(uint8(i + 1)));
        for (uint256 i = 0; i < k; i++) bs.pop();
        out = bs;
        assembly { slotWord := sload(bs.slot) mstore(0, bs.slot) let b := keccak256(0, 32) d0 := sload(b) d1 := sload(add(b, 1)) }
        delete bs;
    }
    function bytesPushRef() external returns (bytes memory out) {
        bs.push() = 0x41; bs.push(); bs.push(0x43); bs.push() = bytes1(uint8(bs.length + 0x30));
        out = bs; delete bs;
    }
    function bytesPopEmpty() external returns (uint256) { bs.pop(); return 1; }
    function strPush() external returns (string memory out, uint256 l) {
        str = "hi"; bytes(str).push(bytes1("!")); bytes(str).push("?"); bytes(str).pop();
        out = str; l = bytes(str).length; delete str;
    }
    function newArrays(uint256 n) external pure returns (uint256 r, uint256 l1, uint256 l2, uint256 l3, uint256 l4) {
        uint256[] memory x = new uint256[](n);
        bytes memory b = new bytes(n);
        string memory s = new string(n);
        S[] memory ss = new S[](n);
        uint256[][] memory nn = new uint256[][](n);
        l1 = x.length; l2 = b.length; l3 = bytes(s).length; l4 = ss.length * 100 + nn.length;
        for (uint256 i = 0; i < n; i++) { r += x[i] + uint8(b[i]) + ss[i].a + ss[i].b + nn[i].length; nn[i] = new uint256[](i); x[i] = i; }
        for (uint256 i = 0; i < n; i++) r = r * 10 + nn[i].length + x[i];
    }
    function newHuge(uint256 n) external pure returns (uint256) { uint256[] memory x = new uint256[](n); return x.length; }
    function newBytesHuge(uint256 n) external pure returns (uint256) { bytes memory x = new bytes(n); return x.length; }
    function literals() external pure returns (uint256 r, uint256 l) {
        uint8[3] memory x = [1, 2, 3];
        uint16[3] memory y = [1, 2, 300];
        int8[2] memory z = [int8(-1), 2];
        uint256[3] memory w = [uint256(1), 2, 3];
        uint8[2][2] memory q = [[1, 2], [3, 4]];
        r = x[2] + y[2] + uint256(int256(z[0]) + 5) + w[1] + q[1][0] + sum3([uint256(7), 8, 9]);
        l = x.length * 10000 + y.length * 1000 + z.length * 100 + w.length * 10 + q.length + [1, 2, 3, 4].length * 100000;
    }
    function sum3(uint256[3] memory v) internal pure returns (uint256) { return v[0] + v[1] + v[2]; }
    function concat(bytes memory p, string memory q) external returns (bytes memory o1, string memory o2, bytes memory o3, uint256 l) {
        bs = hex"aabb"; str = "st";
        o1 = bytes.concat(p, bs, bytes2(0x1122), hex"", bytes(q), "lit");
        o2 = string.concat(q, str, "", "lit", string(p));
        o3 = bytes.concat();
        l = bytes(string.concat()).length + o3.length;
        delete bs; delete str;
    }
}
