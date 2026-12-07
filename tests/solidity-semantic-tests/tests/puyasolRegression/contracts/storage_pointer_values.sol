// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// A storage pointer's slot handle (a `T storage` local, parameter or call
// result) reaching a value or memory place, and storage pointers bound through
// conditional tuples and modifier chains. Every function
// re-initialises the state it reads, so calls do not depend on their order.
// Expectations follow solc: storage -> memory copies, the pointer itself aliases.

struct Inner { uint128 a; uint64 b; uint256 c; }
struct Outer { uint256 x; Inner p; Inner q; }
struct Wrap { uint256 k; Inner inner; }
struct Dyn { uint256 n; string s; uint256[] xs; }

abstract contract State {
    Outer s;
    mapping(uint256 => Inner) mp;
    Inner[] arr;
    Inner single;
    bool paused;
    uint256[] u1;
    uint256[] u2;
    bytes b1;
    bytes b2;
    string s1;
    uint256[3] f1;
    Dyn d1;
    Dyn d2;
    mapping(uint256 => uint256) m1;
    mapping(uint256 => uint256) m2;

    function reset() internal {
        s.p = Inner(1, 2, 3);
        s.q = Inner(4, 5, 6);
        mp[1] = Inner(7, 8, 9);
        single = Inner(13, 14, 15);
        delete arr;
        arr.push(Inner(10, 11, 12));
        delete u1; u1.push(1); u1.push(2); u1.push(3);
        delete u2; u2.push(4); u2.push(5);
        b1 = hex"0102";
        b2 = hex"03";
        s1 = "abc";
        f1 = [uint256(7), 8, 9];
        d1.n = 1; d1.s = "d1"; delete d1.xs; d1.xs.push(11);
        d2.n = 2; d2.s = "d2"; delete d2.xs; d2.xs.push(21); d2.xs.push(22);
        m1[5] = 0; m2[5] = 0; m1[3] = 0; m2[3] = 0;
    }

    function getP() internal view returns (Inner storage) { return s.p; }
}

/// `m = p`, `m = f()` into memory places: each is a copy (fix 1).
contract StoragePointerCopies is State {
    function assignLocal() external returns (uint256, uint256, uint256, uint256, uint256) {
        reset();
        Inner storage p = s.p;
        Inner memory m;
        m = p;
        m.a = 100;  // the copy, not storage
        p.c = 33;   // storage, not the copy
        return (m.a, m.b, m.c, s.p.a, s.p.c);
    }

    function assignCall() external returns (uint256, uint256, uint256, uint256, uint256) {
        reset();
        Inner memory m;
        m = getP();
        m.a = 100;
        s.p.c = 33;
        return (m.a, m.b, m.c, s.p.a, s.p.c);
    }

    function assignElement() external returns (uint256, uint256, uint256, uint256, uint256) {
        reset();
        Inner storage p = s.p;
        Inner[] memory ma = new Inner[](2);
        ma[0] = p;
        ma[1] = getP();
        ma[0].a = 100;  // ma[1] is a copy of its own
        p.c = 33;
        return (ma[0].a, ma[0].c, ma[1].a, ma[1].c, s.p.a);
    }

    function assignFixedElement() external returns (uint256, uint256, uint256, uint256, uint256) {
        reset();
        Inner storage p = s.p;
        Inner[2] memory fa;
        fa[0] = p;
        fa[0].b = 99;
        return (fa[0].a, fa[0].b, fa[0].c, s.p.b, fa[1].a);
    }

    function assignField() external returns (uint256, uint256, uint256, uint256, uint256) {
        reset();
        Inner storage p = s.p;
        Wrap memory w;
        w.inner = p;
        w.inner.a = 100;
        p.c = 33;
        Wrap memory v;
        v.inner = getP();
        return (w.inner.a, w.inner.c, v.inner.a, v.inner.c, s.p.a);
    }

    function rebindParam(Inner memory x) internal returns (uint256, uint256) {
        Inner storage p = s.p;
        x = p;  // rebinds the parameter to a copy; the caller's object keeps its value
        x.a = 100;
        return (x.a, s.p.a);
    }

    function assignParam() external returns (uint256, uint256, uint256) {
        reset();
        Inner memory n = Inner(50, 51, 52);
        (uint256 a, uint256 b) = rebindParam(n);
        return (a, b, n.a);
    }

    function assignChain() external returns (uint256, uint256, uint256, uint256) {
        reset();
        Inner storage p = s.p;
        Inner memory m;
        Inner memory n;
        m = n = p;
        p.a = 77;
        return (m.a, n.a, n.c, s.p.a);
    }

    function assignArrays() external returns (uint256, uint256, uint256, uint256, uint256, uint256) {
        reset();
        uint256[] storage pu = u1;
        uint256[] memory mu;
        mu = pu;
        mu[0] = 100;
        pu.push(4);
        uint256[3] storage f3 = f1;
        uint256[3] memory m3;
        m3 = f3;
        m3[1] = 100;
        return (mu.length, mu[0], u1[0], u1.length, m3[1], f1[1]);
    }

    function assignBytes() external returns (uint256, uint256, uint256, uint256, uint256) {
        reset();
        bytes storage sb = b1;
        bytes memory mb;
        mb = sb;
        mb[0] = 0xff;
        string storage ss = s1;
        string memory ms;
        ms = ss;
        s1 = "abcdef";
        return (mb.length, uint8(mb[0]), uint8(b1[0]), bytes(ms).length, bytes(s1).length);
    }

    function assignNested() external returns (uint256, uint256, uint256, uint256, uint256) {
        reset();
        Dyn storage pd = d1;
        Dyn memory md;
        md = pd;
        md.xs[0] = 99;
        pd.xs.push(12);
        Inner[] storage pa = arr;
        Inner memory e;
        e = pa[0];
        e.a = 100;
        return (md.xs.length, md.xs[0], d1.xs[0], e.a, arr[0].a);
    }
}

/// Storage pointers bound through conditional tuples write the chosen slot (fix 2);
/// a memory component of the same tuple is a copy.
contract StoragePointerTernaries is State {
    function tupleState(bool c) external returns (uint256, uint256, uint256) {
        reset();
        (Inner storage t, uint256 n) = c ? (s.p, 1) : (s.q, 2);
        t.a = 50;
        return (n, s.p.a, s.q.a);
    }

    function tupleStateMap(bool c) external returns (uint256, uint256, uint256) {
        reset();
        (Inner storage t, uint256 n) = c ? (s.p, 1) : (mp[1], 2);
        t.a = 50;
        return (n, s.p.a, mp[1].a);
    }

    function tupleElementLocal(bool c) external returns (uint256, uint256, uint256) {
        reset();
        Inner storage p = s.p;
        (Inner storage t, uint256 n) = c ? (arr[0], 1) : (p, 2);
        t.a = 50;
        return (n, arr[0].a, s.p.a);
    }

    function tupleCallMap(bool c) external returns (uint256, uint256, uint256) {
        reset();
        (Inner storage t, uint256 n) = c ? (getP(), 1) : (mp[1], 2);
        t.a = 50;
        return (n, s.p.a, mp[1].a);
    }

    function tupleSingle(bool c) external returns (uint256, uint256, uint256) {
        reset();
        (Inner storage t, uint256 n) = c ? (single, 1) : (s.q, 2);
        t.a = 50;
        return (n, single.a, s.q.a);
    }

    function tupleTwo(bool c) external returns (uint256, uint256, uint256, uint256) {
        reset();
        (Inner storage t, Inner storage u) = c ? (single, mp[1]) : (arr[0], s.q);
        t.a = 50;
        u.a = 60;
        return (single.a, mp[1].a, arr[0].a, s.q.a);
    }

    function tupleNested(bool c1, bool c2) external returns (uint256, uint256, uint256, uint256) {
        reset();
        Inner storage p = s.p;
        Inner storage q = s.q;
        Inner storage r = mp[1];
        (Inner storage t, uint256 n) = c1 ? (p, 1) : (c2 ? (q, 2) : (r, 3));
        t.a = 50;
        return (n, s.p.a, s.q.a, mp[1].a);
    }

    function tupleInnerTernary(bool c1, bool c2) external returns (uint256, uint256, uint256, uint256) {
        reset();
        Inner storage p = s.p;
        Inner storage q = s.q;
        Inner storage r = mp[1];
        (Inner storage t, uint256 n) = c1 ? (c2 ? p : q, 1) : (r, 2);
        t.a = 50;
        return (n, s.p.a, s.q.a, mp[1].a);
    }

    function tupleReassign(bool c) external returns (uint256, uint256, uint256, uint256) {
        reset();
        Inner storage t = s.p;
        uint256 n;
        (t, n) = c ? (s.q, 1) : (mp[1], 2);
        t.a = 50;
        return (n, s.p.a, s.q.a, mp[1].a);
    }

    function tupleStorageAndMemory(bool c) external returns (uint256, uint256, uint256, uint256, uint256) {
        reset();
        Inner storage p = s.p;
        Inner storage q = s.q;
        (Inner storage a, Inner memory b) = c ? (p, p) : (q, q);
        b.a = 77;   // the copy
        a.c = 55;   // the chosen slot; b keeps the value it copied
        return (a.a, b.a, b.c, s.p.c, s.q.c);
    }

    function tupleMemory(bool c) external returns (uint256, uint256, uint256, uint256, uint256) {
        reset();
        Inner storage p = s.p;
        Inner storage q = s.q;
        (Inner memory m, uint256 x) = c ? (p, 1) : (q, 2);
        m.a = 77;
        p.c = 55;
        return (x, m.a, m.c, s.p.a, s.p.c);
    }

    function tupleAssignMemory(bool c) external returns (uint256, uint256, uint256, uint256, uint256) {
        reset();
        Inner storage p = s.p;
        Inner storage q = s.q;
        Inner memory m;
        uint256 x;
        (m, x) = c ? (p, 1) : (q, 2);
        m.a = 77;
        p.c = 55;
        return (x, m.a, m.c, s.p.a, s.p.c);
    }

    function tupleBytes(bool c) external returns (uint256, uint256, uint256) {
        reset();
        (bytes storage sb, uint256 n) = c ? (b1, 1) : (b2, 2);
        sb.push(0x07);
        return (n, b1.length, b2.length);
    }

    function tupleArray(bool c) external returns (uint256, uint256, uint256) {
        reset();
        (uint256[] storage x, uint256 n) = c ? (u1, 1) : (u2, 2);
        x.push(n);
        return (u1.length, u2.length, x[x.length - 1]);
    }

    function tupleMapping(bool c) external returns (uint256, uint256) {
        reset();
        (mapping(uint256 => uint256) storage mm, uint256 n) = c ? (m1, 1) : (m2, 2);
        mm[5] = n + 10;
        return (m1[5], m2[5]);
    }

    function tupleDynamicMemory(bool c) external returns (uint256, uint256, uint256, uint256) {
        reset();
        Dyn storage pd = d1;
        Dyn storage qd = d2;
        (Dyn memory md, uint256 n) = c ? (pd, 1) : (qd, 2);
        md.xs[0] = 99;
        return (n, md.xs.length, md.n, d1.xs[0] + d2.xs[0]);
    }

    function tupleArrayMemory(bool c) external returns (uint256, uint256, uint256, uint256) {
        reset();
        uint256[] storage pu = u1;
        (uint256[] memory mu, uint256 n) = c ? (pu, 1) : (u2, 2);
        mu[0] = 99;
        return (n, mu.length, u1[0], u2[0]);
    }
}

library ModifiedRefs {
    modifier lm() { _; }
    function entry(mapping(uint256 => uint256) storage m) internal lm returns (mapping(uint256 => uint256) storage) {
        return m;
    }
    function list(uint256[] storage a) internal lm returns (uint256[] storage) { return a; }
}

/// Storage returns and parameters of functions with modifiers refer to the right slot (fix 3).
contract StoragePointerModifiers is State {
    modifier mod() { require(!paused); _; }
    modifier twice() { _; _; }
    modifier chk(Inner storage x) { require(x.a < 100); _; }

    function gTuple() internal mod returns (Inner storage, uint256) { return (s.q, 1); }
    function gNamed() internal mod returns (Inner storage st) { st = s.q; }
    function gUnnamed() internal mod returns (Inner storage) { return mp[1]; }
    function gParam(Inner storage x) internal mod returns (uint256) { x.a += 1; return x.a; }
    function gPass(Inner storage x) internal mod returns (Inner storage) { return x; }
    function gList(uint256[] storage a) internal mod returns (uint256[] storage) { return a; }
    function gTwo() internal mod returns (Inner storage a, Inner storage b) { a = s.q; b = mp[1]; }
    function gBytes() internal mod returns (bytes storage) { return b2; }
    function gTwice() internal twice returns (Inner storage st) { st = s.q; st.a += 1; }
    function gChecked() internal chk(s.p) returns (Inner storage) { return s.q; }
    function gListN() internal mod returns (uint256[] storage, uint256) { return (u2, 1); }
    function gDyn() internal mod returns (Dyn storage) { return d1; }
    function gTernary(bool c) internal mod returns (Inner storage) { return c ? s.p : mp[1]; }
    function gMapping() internal mod returns (mapping(uint256 => uint256) storage) { return m2; }
    function gMemory() internal mod returns (Inner memory) { Inner storage p = s.p; return p; }
    function gMemoryNamed() internal mod returns (Inner memory r) { Inner storage p = s.p; r = p; }

    function modTuple() external returns (uint256, uint256, uint256) {
        reset();
        (Inner storage t, uint256 n) = gTuple();
        t.a = 50;
        return (n, s.p.a, s.q.a);
    }

    function modNamed() external returns (uint256, uint256) {
        reset();
        gNamed().a = 50;
        return (s.p.a, s.q.a);
    }

    function modUnnamed() external returns (uint256, uint256) {
        reset();
        Inner storage t = gUnnamed();
        t.a = 50;
        return (mp[1].a, s.p.a);
    }

    function modParam() external returns (uint256, uint256, uint256) {
        reset();
        uint256 r = gParam(s.q);
        return (r, s.q.a, s.p.a);
    }

    function modPass() external returns (uint256, uint256) {
        reset();
        gPass(mp[1]).a = 50;
        return (mp[1].a, s.p.a);
    }

    function modLibrary() external returns (uint256, uint256, uint256, uint256) {
        reset();
        ModifiedRefs.entry(m1)[3] = 30;
        ModifiedRefs.list(u2).push(9);
        return (m1[3], m2[3], u2.length, u2[2]);
    }

    function modList() external returns (uint256, uint256) {
        reset();
        gList(u2).push(9);
        return (u1.length, u2.length);
    }

    function modTwo() external returns (uint256, uint256, uint256) {
        reset();
        (Inner storage x, Inner storage y) = gTwo();
        x.a = 50;
        y.a = 60;
        return (s.p.a, s.q.a, mp[1].a);
    }

    function modBytes() external returns (uint256, uint256) {
        reset();
        gBytes().push(0x09);
        return (b1.length, b2.length);
    }

    function modTwice() external returns (uint256, uint256, uint256) {
        reset();
        Inner storage t = gTwice();
        t.c = 60;
        return (s.q.a, s.q.c, s.p.a);
    }

    function modTernaryCall(bool c) external returns (uint256, uint256) {
        reset();
        Inner storage t = c ? gUnnamed() : s.q;
        t.a = 50;
        return (mp[1].a, s.q.a);
    }

    function modToMemory() external returns (uint256, uint256, uint256, uint256, uint256) {
        reset();
        Inner memory m = gUnnamed();
        Inner memory n;
        n = gUnnamed();
        m.a = 100;
        mp[1].c = 90;
        return (m.a, m.c, n.a, n.c, mp[1].a);
    }

    function modStorageArgument() external returns (uint256, uint256) {
        reset();
        gChecked().a = 50;
        return (s.p.a, s.q.a);
    }

    function modListTuple() external returns (uint256, uint256) {
        reset();
        (uint256[] storage a, uint256 n) = gListN();
        a.push(n);
        return (u2.length, u2[2]);
    }

    function modDyn() external returns (uint256, uint256) {
        reset();
        gDyn().xs.push(4);
        return (d1.xs.length, d1.xs[1]);
    }

    function modTernaryReturn(bool c) external returns (uint256, uint256) {
        reset();
        gTernary(c).a = 50;
        return (s.p.a, mp[1].a);
    }

    function modMapping() external returns (uint256, uint256) {
        reset();
        gMapping()[3] = 33;
        return (m1[3], m2[3]);
    }

    function modMemoryReturn() external returns (uint256, uint256, uint256) {
        reset();
        Inner memory a = gMemory();
        a.a = 100;
        Inner memory b = gMemoryNamed();
        return (a.a, b.a, s.p.a);
    }
}
