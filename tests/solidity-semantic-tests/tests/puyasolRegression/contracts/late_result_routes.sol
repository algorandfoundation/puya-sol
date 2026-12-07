// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

/// The routes by which a modifier's code after the body reaches the object a function returns. solc reads a memory
/// result when the function exits, so each write is part of the returned value. The builder takes the copy of an
/// unnamed result at the return statement unless something can write the returned object: every route here must
/// be seen by the alias graph. `u*`: unnamed results, `n*`: named results, `g*`: the same aliases without a
/// modifier.
struct Pair {
    uint256 a;
    uint256 b;
}
struct Holder {
    Pair inner;
    uint256[] list;
}

contract LateResultRoutes {
    uint256 flag = 1;

    modifier lock() {
        require(flag != 2);
        flag = 2;
        _;
        flag = 1;
    }
    modifier bumpPair(Pair memory m) {
        _;
        m.a += 10;
    }
    modifier bumpList(uint256[] memory m) {
        _;
        m[0] += 10;
    }
    modifier bumpHolder(Holder memory h) {
        _;
        h.inner.a += 10;
        h.list[0] += 10;
    }
    modifier bumpFixed(uint256[2] memory f) {
        _;
        f[0] += 10;
    }
    modifier bumpPairs(Pair[] memory a) {
        _;
        a[0].a += 10;
    }
    modifier bumpBytes(bytes memory b) {
        _;
        b[0] = 0x7a;
    }
    modifier bumpByHelper(Pair memory m) {
        _;
        touch(m);
    }

    modifier peek(Pair memory m) {
        _;
        flag = m.a > 0 ? 1 : 1;
    }
    modifier viaLocal(Pair memory m) {
        _;
        Pair memory t = m;
        t.a += 10;
    }
    modifier viaHolder(Pair memory m) {
        Holder memory h;
        h.inner = m;
        _;
        h.inner.a += 10;
    }

    function touch(Pair memory m) internal pure {
        m.a += 10;
    }
    function same(Pair memory m) internal pure returns (Pair memory) {
        return m;
    }
    function innerOf(Holder memory h) internal pure returns (Pair memory) {
        return h.inner;
    }

    // Unnamed results: the modifier writes what is returned.
    function uDirect(Pair memory p) external bumpPair(p) returns (Pair memory) {
        return p;
    }
    function uLocal(Pair memory p) external bumpPair(p) returns (Pair memory) {
        Pair memory q = p;
        return q;
    }
    function uCall(Pair memory p) external bumpPair(p) returns (Pair memory) {
        return same(p);
    }
    function uTernary(Pair memory p) external bumpPair(p) returns (Pair memory) {
        return p.a > 0 ? p : Pair(0, 0);
    }
    function uMember(Holder memory h) external bumpHolder(h) returns (Pair memory) {
        return h.inner;
    }
    function uMemberList(Holder memory h) external bumpHolder(h) returns (uint256[] memory) {
        return h.list;
    }
    function uMemberCall(Holder memory h) external bumpHolder(h) returns (Pair memory) {
        return innerOf(h);
    }
    function uHolder(Holder memory h) external bumpPair(h.inner) returns (Holder memory) {
        return h;
    }
    function uInnerBoth(Holder memory h) external bumpPair(h.inner) returns (Pair memory) {
        return h.inner;
    }
    function uWrap(Pair memory p) external bumpPair(p) returns (Holder memory) {
        return Holder(p, new uint256[](1));
    }
    function uWrapMember(Pair memory p) external bumpPair(p) returns (Pair memory) {
        Holder memory h = Holder(p, new uint256[](1));
        return h.inner;
    }
    function uStored(Pair memory p) external bumpPair(p) returns (Pair[] memory) {
        Pair[] memory arr = new Pair[](1);
        arr[0] = p;
        return arr;
    }
    function uElementOf(Pair memory p) external bumpPair(p) returns (Pair memory) {
        Pair[] memory arr = new Pair[](1);
        arr[0] = p;
        return arr[0];
    }
    function uElement(Pair[] memory arr) external bumpPairs(arr) returns (Pair memory) {
        return arr[0];
    }
    function uFieldAssign(Pair memory p) external bumpPair(p) returns (Holder memory) {
        Holder memory h;
        h.inner = p;
        h.list = new uint256[](1);
        return h;
    }
    function uTuple(Pair memory p, uint256[] memory x) external bumpPair(p) bumpList(x) returns (Pair memory, uint256[] memory) {
        return (p, x);
    }
    function uHelper(Pair memory p) external bumpByHelper(p) returns (Pair memory) {
        return p;
    }
    function uLock() external lock returns (Pair memory) {
        return Pair(1, 2);
    }
    function uLockBump(Pair memory p) external lock bumpPair(p) returns (Pair memory) {
        return p;
    }
    function uFixed(uint256[2] memory f) external bumpFixed(f) returns (uint256[2] memory) {
        return f;
    }
    function uList(uint256[] memory x) external bumpList(x) returns (uint256[] memory) {
        return x;
    }
    function uBytes(bytes memory b) external bumpBytes(b) returns (bytes memory) {
        return b;
    }

    // More sources of the returned object, and more ways an argument reaches it.
    function pick(Pair memory a, Pair memory b, bool first) internal pure returns (Pair memory) {
        return first ? a : b;
    }
    function hold(Pair memory a) internal pure returns (Pair memory r) {
        r = a;
    }
    function big(uint256 n) internal pure returns (Holder memory) {
        uint256[] memory list = new uint256[](2);
        return Holder(Pair(n, n + 1), list);
    }
    function uInlineArray(Pair memory p) external bumpPair(p) returns (Pair[2] memory) {
        return [p, p];
    }
    function uInlineLocal(Pair memory p) external bumpPair(p) returns (Pair[2] memory) {
        Pair[2] memory a = [p, Pair(5, 6)];
        return a;
    }
    function uPick(Pair memory p, Pair memory q) external bumpPair(q) returns (Pair memory) {
        return pick(p, q, false);
    }
    function uHold(Pair memory p) external bumpPair(p) returns (Pair memory) {
        return hold(p);
    }
    function uArgWrap(Pair memory p, uint256[] memory x) external bumpHolder(Holder(p, x)) returns (Pair memory) {
        return p;
    }
    function uArgCall(Pair memory p) external bumpPair(same(p)) returns (Pair memory) {
        return p;
    }
    function uArgTernary(Pair memory p, Pair memory q) external bumpPair(flag > 0 ? p : q) returns (Pair memory) {
        return p;
    }
    function uArgElement(Pair[] memory arr) external bumpPair(arr[0]) returns (Pair[] memory) {
        return arr;
    }
    function uViaLocal(Pair memory p) external viaLocal(p) returns (Pair memory) {
        return p;
    }
    function uViaHolder(Pair memory p) external viaHolder(p) returns (Pair memory) {
        return p;
    }
    // Nothing writes the returned object after the body.
    function uPeek(Pair memory p) external peek(p) returns (Pair memory) {
        return p;
    }
    function uOther(Pair memory p, Pair memory q) external bumpPair(q) returns (Pair memory) {
        return p;
    }
    function uLockParam(Pair memory p) external lock returns (Pair memory) {
        return p;
    }
    function uLockBig(uint256 n) external lock returns (Holder memory) {
        return big(n);
    }
    function uLockBodyWrite(Pair memory p) external lock returns (Pair memory) {
        p.a += 5;
        return p;
    }
    function uLockNew(uint256 n) external lock returns (uint256[] memory) {
        uint256[] memory a = new uint256[](2);
        a[0] = n;
        return a;
    }
    function uLockBytes(bytes memory b) external lock returns (bytes memory) {
        return bytes.concat(b, b);
    }

    // An internal function under the modifier, called by a function without one.
    function inner(Pair memory p) internal bumpPair(p) returns (Pair memory) {
        return p;
    }
    function uInternal(Pair memory p) external returns (Pair memory) {
        return inner(p);
    }
    function innerMember(Holder memory h) internal bumpHolder(h) returns (Pair memory) {
        return h.inner;
    }
    function uInternalMember(Holder memory h) external returns (Pair memory) {
        return innerMember(h);
    }

    // Named results.
    function nDirect(Pair memory p) external bumpPair(p) returns (Pair memory r) {
        r = p;
    }
    function nCall(Pair memory p) external bumpPair(p) returns (Pair memory r) {
        r = same(p);
    }
    function nMember(Holder memory h) external bumpHolder(h) returns (Pair memory r) {
        r = h.inner;
    }
    function nMemberList(Holder memory h) external bumpHolder(h) returns (uint256[] memory r) {
        r = h.list;
    }
    function nInnerBoth(Holder memory h) external bumpPair(h.inner) returns (Pair memory r) {
        r = h.inner;
    }
    function nWrap(Pair memory p) external bumpPair(p) returns (Holder memory r) {
        r = Holder(p, new uint256[](1));
    }
    function nStored(Pair memory p) external bumpPair(p) returns (Pair[] memory r) {
        r = new Pair[](1);
        r[0] = p;
    }
    function nElement(Pair[] memory arr) external bumpPairs(arr) returns (Pair memory r) {
        r = arr[0];
    }
    function nFieldAssign(Pair memory p) external bumpPair(p) returns (Holder memory r) {
        r.inner = p;
        r.list = new uint256[](1);
    }

    // The same aliases without a modifier: the write follows the binding inside the body.
    function gMember(Holder memory h) external pure returns (Pair memory r) {
        r = h.inner;
        h.inner.a += 10;
    }
    function gMemberLocal(Holder memory h) external pure returns (uint256, Pair memory) {
        Pair memory q = h.inner;
        h.inner.a += 10;
        return (q.a, q);
    }
    function gElement(Pair[] memory arr) external pure returns (Pair memory r) {
        r = arr[0];
        arr[0].a += 10;
    }
    function gWrap(Pair memory p) external pure returns (Holder memory r) {
        r = Holder(p, new uint256[](1));
        p.a += 10;
    }
    function gStored(Pair memory p) external pure returns (Pair[] memory r) {
        r = new Pair[](1);
        r[0] = p;
        p.a += 10;
    }
    function gFieldAssign(Pair memory p) external pure returns (Holder memory r) {
        r.inner = p;
        r.list = new uint256[](1);
        p.a += 10;
    }
}

/// The same with assembly in the program: a write through a named reference, and an address that one modifier
/// stores and another writes to. Assembly makes every object of the frames it reaches a reference.
contract LateResultRoutesAssembly {
    uint256 flag = 1;
    uint256 stored;

    modifier lock() {
        require(flag != 2);
        flag = 2;
        _;
        flag = 1;
    }
    modifier bumpPair(Pair memory m) {
        _;
        m.a += 10;
    }
    modifier bumpAsm(Pair memory m) {
        _;
        assembly {
            mstore(m, add(mload(m), 10))
        }
    }
    modifier stash(Pair memory m) {
        assembly {
            sstore(stored.slot, m)
        }
        _;
    }
    modifier pokeStashed() {
        _;
        assembly {
            let p := sload(stored.slot)
            mstore(p, add(mload(p), 10))
        }
    }

    function big(uint256 n) internal pure returns (Holder memory) {
        uint256[] memory list = new uint256[](2);
        return Holder(Pair(n, n + 1), list);
    }
    function uAsm(Pair memory p) external bumpAsm(p) returns (Pair memory) {
        return p;
    }
    function uStash(Pair memory p) external stash(p) pokeStashed returns (Pair memory) {
        return p;
    }
    function uDirect(Pair memory p) external bumpPair(p) returns (Pair memory) {
        return p;
    }
    function uLockParam(Pair memory p) external lock returns (Pair memory) {
        return p;
    }
    function uLockBig(uint256 n) external lock returns (Holder memory) {
        return big(n);
    }
}
