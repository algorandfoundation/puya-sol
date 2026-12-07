// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// A memory object assigned to storage. solc takes the right side's reference, runs the left side and copies the
// object as it is then: what the left side writes into the object is stored, and a variable the left side points
// at another object still gives the object it referred to. Every function makes one such assignment and answers
// three numbers of what storage holds after it.
contract StoredAfterLeftSide {
    struct P { uint256 a; uint256 b; }
    struct H { uint256 k; P p; }
    struct D { uint256 a; uint256[] list; }

    mapping(uint256 => P) ps;
    mapping(uint256 => H) hs;
    mapping(uint256 => D) ds;
    mapping(uint256 => uint256[]) lists;
    mapping(uint256 => uint256[][]) nested;
    mapping(uint256 => P[]) groups;
    mapping(uint256 => uint256[2]) pairs;
    mapping(uint256 => bytes) blobs;
    mapping(uint256 => string) names;
    P[] all;
    uint256 n;

    function bump(P memory q) internal pure returns (uint256) { q.a = 7; return 7; }
    function bumpList(uint256[] memory q) internal pure returns (uint256) { q[0] = 7; return 7; }
    function bumpPair(uint256[2] memory q) internal pure returns (uint256) { q[0] = 7; return 7; }
    function bumpText(bytes memory q) internal pure returns (uint256) { q[0] = "z"; return 7; }
    function bumpD(D memory q) internal pure returns (uint256) { q.a = 7; q.list[0] = 8; return 7; }
    function same(P memory q) internal pure returns (P memory) { return q; }
    function slotOf(P memory q) internal returns (H storage) { q.a = 7; return hs[7]; }
    function list2() internal pure returns (uint256[] memory a) { a = new uint256[](2); a[0] = 1; a[1] = 2; }

    // A struct that fits one value.
    function structWrite() external returns (uint256, uint256, uint256) {
        P memory p = P(1, 2);
        ps[p.a = 7] = p;
        return (ps[7].a, ps[7].b, p.a);
    }
    function structCall() external returns (uint256, uint256, uint256) {
        P memory p = P(1, 2);
        ps[bump(p)] = p;
        return (ps[7].a, ps[7].b, p.a);
    }
    function structRepoint() external returns (uint256, uint256, uint256) {
        P memory p = P(1, 2);
        ps[(p = P(3, 4)).a] = p;
        return (ps[3].a, ps[3].b, p.a);
    }
    function structMemberTarget() external returns (uint256, uint256, uint256) {
        P memory p = P(1, 2);
        hs[bump(p)].p = p;
        return (hs[7].p.a, hs[7].p.b, p.a);
    }
    function structElementTarget() external returns (uint256, uint256, uint256) {
        P memory p = P(1, 2);
        all.push();
        all[all.length + bump(p) - 8] = p;
        return (all[all.length - 1].a, all[all.length - 1].b, p.a);
    }
    function structPointerTarget() external returns (uint256, uint256, uint256) {
        P memory p = P(1, 2);
        slotOf(p).p = p;
        return (hs[7].p.a, hs[7].p.b, p.a);
    }
    function structTuple() external returns (uint256, uint256, uint256) {
        P memory p = P(1, 2);
        (ps[bump(p)], n) = (p, 5);
        return (ps[7].a, ps[7].b, n);
    }
    function structTupleWrite() external returns (uint256, uint256, uint256) {
        P memory p = P(1, 2);
        (ps[p.a = 7], n) = (p, 5);
        return (ps[7].a, ps[7].b, n);
    }
    function structNestedSource() external returns (uint256, uint256, uint256) {
        H memory h = H(0, P(1, 2));
        ps[bump(h.p)] = h.p;
        return (ps[7].a, ps[7].b, h.p.a);
    }
    function structConditional(bool first) external returns (uint256, uint256, uint256) {
        P memory p = P(1, 2);
        P memory q = P(3, 4);
        ps[bump(p) + bump(q) - 7] = first ? p : q;
        return (ps[7].a, ps[7].b, q.a);
    }
    function structCallResult() external returns (uint256, uint256, uint256) {
        P memory p = P(1, 2);
        ps[bump(p)] = same(p);
        return (ps[7].a, ps[7].b, p.a);
    }
    function structAlias() external returns (uint256, uint256, uint256) {
        P memory p = P(1, 2);
        P memory other = p;
        ps[other.a = 7] = p;
        return (ps[7].a, ps[7].b, p.a);
    }
    // A component of a tuple inside a tuple, with a later component of the outer one that writes or re-points it.
    function nestedTupleWrite() external returns (uint256, uint256, uint256) {
        P memory p = P(1, 2);
        P memory q = P(3, 4);
        ((ps[1], ps[2]), n) = ((p, q), p.a = 7);
        return (ps[1].a, ps[2].a, n);
    }
    function nestedTupleRepoint() external returns (uint256, uint256, uint256) {
        P memory p = P(1, 2);
        P memory q = P(3, 4);
        ((ps[1], ps[2]), n) = ((p, q), (p = P(5, 6)).a);
        return (ps[1].a, ps[2].a, n);
    }
    // The left side runs code that cannot reach the object.
    function structIncrement() external returns (uint256, uint256, uint256) {
        P memory p = P(1, 2);
        uint256 k = n;
        ps[n++] = p;
        return (ps[k].a, ps[k].b, n - k);
    }
    // A struct built on the right side holds what its arguments were then.
    function structBuiltInPlace() external returns (uint256, uint256, uint256) {
        P memory p = P(1, 2);
        ps[bump(p)] = P(p.a, p.b);
        return (ps[7].a, ps[7].b, p.a);
    }

    // An array of a length known at run time.
    function listWrite() external returns (uint256, uint256, uint256) {
        uint256[] memory a = new uint256[](2);
        a[0] = 1;
        a[1] = 2;
        lists[a[0] = 7] = a;
        return (lists[7].length, lists[7][0], lists[7][1]);
    }
    function listCall() external returns (uint256, uint256, uint256) {
        uint256[] memory a = new uint256[](2);
        a[0] = 1;
        a[1] = 2;
        lists[bumpList(a)] = a;
        return (lists[7].length, lists[7][0], lists[7][1]);
    }
    function listRepoint() external returns (uint256, uint256, uint256) {
        uint256[] memory a = new uint256[](2);
        a[0] = 1;
        a[1] = 2;
        lists[(a = new uint256[](3)).length] = a;
        return (lists[3].length, lists[3][0], a.length);
    }
    function listTuple() external returns (uint256, uint256, uint256) {
        uint256[] memory a = new uint256[](2);
        a[0] = 1;
        a[1] = 2;
        (lists[a[0] = 7], n) = (a, 5);
        return (lists[7].length, lists[7][0], n);
    }
    // A pushed value: solc runs the base before the argument.
    function listPush() external returns (uint256, uint256, uint256) {
        uint256[] memory a = new uint256[](2);
        a[0] = 1;
        a[1] = 2;
        nested[bumpList(a)].push(a);
        uint256 last = nested[7].length - 1;
        return (nested[7][last].length, nested[7][last][0], nested[7][last][1]);
    }

    // `x.push() = v` is an assignment: the base runs after the right side.
    function listPushAssigned() external returns (uint256, uint256, uint256) {
        uint256[] memory a = new uint256[](2);
        a[0] = 1;
        a[1] = 2;
        nested[bumpList(a)].push() = a;
        uint256 last = nested[7].length - 1;
        return (nested[7][last].length, nested[7][last][0], nested[7][last][1]);
    }
    function structPush() external returns (uint256, uint256, uint256) {
        P memory p = P(1, 2);
        groups[bump(p)].push(p);
        uint256 last = groups[7].length - 1;
        return (groups[7][last].a, groups[7][last].b, p.a);
    }
    function structPushAssigned() external returns (uint256, uint256, uint256) {
        P memory p = P(1, 2);
        groups[bump(p)].push() = p;
        uint256 last = groups[7].length - 1;
        return (groups[7][last].a, groups[7][last].b, p.a);
    }
    function structPushAssignedWrite() external returns (uint256, uint256, uint256) {
        P memory p = P(1, 2);
        groups[p.a = 7].push() = p;
        uint256 last = groups[7].length - 1;
        return (groups[7][last].a, groups[7][last].b, p.a);
    }

    // An array of a fixed length that fits one value.
    function pairWrite() external returns (uint256, uint256, uint256) {
        uint256[2] memory a = [uint256(1), 2];
        pairs[a[0] = 7] = a;
        return (pairs[7][0], pairs[7][1], a[0]);
    }
    function pairCall() external returns (uint256, uint256, uint256) {
        uint256[2] memory a = [uint256(1), 2];
        pairs[bumpPair(a)] = a;
        return (pairs[7][0], pairs[7][1], a[0]);
    }

    // Bytes, and a string that is the same object.
    function bytesWrite() external returns (uint256, uint256, uint256) {
        bytes memory b = hex"0102";
        blobs[uint8(b[0] = 0x07)] = b;
        return (blobs[7].length, uint8(blobs[7][0]), uint8(blobs[7][1]));
    }
    function textCall() external returns (uint256, uint256, uint256) {
        bytes memory b = "abc";
        names[bumpText(b)] = string(b);
        return (bytes(names[7]).length, uint8(bytes(names[7])[0]), uint8(bytes(names[7])[1]));
    }

    // A struct with a member of a length known at run time.
    function dynamicStructWrite() external returns (uint256, uint256, uint256) {
        D memory d = D(1, list2());
        ds[d.a = 7] = d;
        return (ds[7].a, ds[7].list.length, ds[7].list[0]);
    }
    function dynamicStructCall() external returns (uint256, uint256, uint256) {
        D memory d = D(1, list2());
        ds[bumpD(d)] = d;
        return (ds[7].a, ds[7].list.length, ds[7].list[0]);
    }
}
