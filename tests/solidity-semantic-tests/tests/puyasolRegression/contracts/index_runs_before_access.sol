// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

library Lists {
    function at(uint256[] memory self, uint256 i) internal pure returns (uint256) { return self[i]; }
    function put(uint256[] memory self, uint256 i, uint256 v) internal pure { self[i] = v; }
}

// An element of a memory object is read or written once its index has run. solc takes the reference of the base,
// runs the index, then reads or writes the object the reference leads to as it is by then: what the index writes
// into the object is what the access finds, and a base variable the index points at another object still gives the
// object it referred to. The base is a variable, a member or an element of one, or no variable at all: a conditional
// between two, an inline array, a struct built in place, a conversion. The last functions are other operands that
// are read after later code ran: the receiver of an attached function, an argument, a mapping key, a tuple
// component. Every function answers three numbers.
contract IndexRunsBeforeAccess {
    using Lists for uint256[];
    struct P { uint256 a; uint256 b; }
    struct S { uint256 x; uint256[4] arr; }
    struct G { uint256 x; P[3] ps; }
    struct T { uint256 x; uint256[] list; }

    mapping(bytes => mapping(uint256 => uint256)) keyed;

    function fresh() internal pure returns (uint256[] memory a) {
        a = new uint256[](8);
        for (uint256 i = 0; i < 8; i++) a[i] = 10 + i;
    }

    function idxReadWrite() external pure returns (uint256, uint256, uint256) {
        uint256[8] memory a;
        a[5] = 1;
        uint256 r = a[(a[5] = 7) - 2];
        return (r, a[5], 0);
    }
    function idxReadWriteDynamic() external pure returns (uint256, uint256, uint256) {
        uint256[] memory a = new uint256[](8);
        a[5] = 1;
        uint256 r = a[(a[5] = 7) - 2];
        return (r, a[5], a.length);
    }
    function idxReadRepoint() external pure returns (uint256, uint256, uint256) {
        uint256[] memory a = new uint256[](8);
        a[3] = 1;
        uint256 r = a[(a = new uint256[](4)).length - 1];
        return (r, a.length, a[3]);
    }
    function idxWriteWrite() external pure returns (uint256, uint256, uint256) {
        uint256[8] memory a;
        a[(a[1] = 2)] = 3;
        return (a[1], a[2], a[3]);
    }
    function idxWriteWriteDynamic() external pure returns (uint256, uint256, uint256) {
        uint256[] memory a = new uint256[](8);
        a[(a[1] = 2)] = 3;
        return (a[1], a[2], a[3]);
    }
    function idxWriteRepoint() external pure returns (uint256, uint256, uint256) {
        uint256[] memory a = new uint256[](8);
        a[(a = new uint256[](4)).length - 2] = 9;
        return (a.length, a[2], a[3]);
    }
    function idxIncrement() external pure returns (uint256, uint256, uint256) {
        uint256[8] memory a;
        a[(a[1] = 2)]++;
        return (a[1], a[2], a[3]);
    }
    function idxCompound() external pure returns (uint256, uint256, uint256) {
        uint256[8] memory a;
        a[1] = 4;
        a[1] += (a[1] = 5);
        return (a[1], a[2], 0);
    }
    function idxCompoundIndex() external pure returns (uint256, uint256, uint256) {
        uint256[8] memory a;
        a[2] = 4;
        a[(a[2] = 2)] += 5;
        return (a[1], a[2], a[3]);
    }
    function idxDelete() external pure returns (uint256, uint256, uint256) {
        uint256[8] memory a;
        a[3] = 6;
        delete a[(a[1] = 2) + (a[3] = 9) - 8];
        return (a[1], a[2], a[3]);
    }
    function idxTupleTarget() external pure returns (uint256, uint256, uint256) {
        uint256[8] memory a;
        uint256 x;
        (a[(a[1] = 2)], x) = (3, 4);
        return (a[1], a[2], x);
    }
    function idxConditionalIndex(bool c) external pure returns (uint256, uint256, uint256) {
        uint256[8] memory a;
        a[2] = 1;
        uint256 r = a[c ? (a[2] = 2) : 0];
        return (r, a[2], a[0]);
    }
    function idxConditionalBase(bool c) external pure returns (uint256, uint256, uint256) {
        uint256[4] memory a;
        uint256[4] memory b;
        b[1] = 3;
        uint256 r = (c ? a : b)[(a[1] = 5) - 4];
        return (r, a[1], b[1]);
    }
    function bytesReadWrite() external pure returns (uint256, uint256, uint256) {
        bytes memory b = "abcdefgh";
        uint256 r = uint8(b[uint8(b[3] = 0x03)]);
        return (r, uint8(b[3]), b.length);
    }
    function bytesWriteWrite() external pure returns (uint256, uint256, uint256) {
        bytes memory b = "abcdefgh";
        b[uint8(b[1] = 0x02)] = 0x09;
        return (uint8(b[1]), uint8(b[2]), uint8(b[3]));
    }
    function memberReadWrite() external pure returns (uint256, uint256, uint256) {
        S memory s;
        s.arr[2] = 1;
        uint256 r = s.arr[(s.arr[2] = 9) - 7];
        return (r, s.arr[2], s.x);
    }
    function memberWriteWrite() external pure returns (uint256, uint256, uint256) {
        S memory s;
        s.arr[(s.arr[1] = 2)] = 3;
        return (s.arr[1], s.arr[2], s.arr[3]);
    }
    function memberWriteOther() external pure returns (uint256, uint256, uint256) {
        S memory s;
        s.arr[(s.x = 2)] = 3;
        return (s.x, s.arr[2], s.arr[3]);
    }
    function memberRepoint() external pure returns (uint256, uint256, uint256) {
        T memory t;
        t.list = new uint256[](8);
        t.list[3] = 1;
        uint256 r = t.list[(t.list = new uint256[](4)).length - 1];
        return (r, t.list.length, t.list[3]);
    }
    function nestedReadWrite() external pure returns (uint256, uint256, uint256) {
        uint256[4][4] memory m;
        m[1][2] = 1;
        uint256 r = m[1][(m[1][2] = 7) - 5];
        return (r, m[1][2], m[2][1]);
    }
    function nestedWriteWrite() external pure returns (uint256, uint256, uint256) {
        uint256[4][4] memory m;
        m[1][(m[1][1] = 2)] = 3;
        return (m[1][1], m[1][2], m[2][1]);
    }
    function nestedOuterIndex() external pure returns (uint256, uint256, uint256) {
        uint256[4][4] memory m;
        m[2][3] = 1;
        uint256 r = m[(m[2][3] = 2)][3];
        return (r, m[2][3], m[3][2]);
    }
    function nestedOuterIndexWrite() external pure returns (uint256, uint256, uint256) {
        uint256[4][4] memory m;
        m[(m[2][3] = 2)][3] = 5;
        return (m[2][3], m[3][2], m[2][2]);
    }
    function nestedDynamicRepoint() external pure returns (uint256, uint256, uint256) {
        uint256[][] memory n = new uint256[][](2);
        n[0] = new uint256[](8);
        n[0][3] = 1;
        uint256 r = n[0][(n[0] = new uint256[](4)).length - 1];
        return (r, n[0].length, n[0][3]);
    }
    function structElementReadWrite() external pure returns (uint256, uint256, uint256) {
        P[3] memory ps;
        ps[1].a = 1;
        uint256 r = ps[(ps[1].a = 7) - 6].a;
        return (r, ps[1].a, ps[1].b);
    }
    function structElementWriteWrite() external pure returns (uint256, uint256, uint256) {
        P[3] memory ps;
        ps[(ps[0].a = 1)].b = 4;
        return (ps[0].a, ps[1].b, ps[0].b);
    }
    function deepReadWrite() external pure returns (uint256, uint256, uint256) {
        G memory g;
        g.ps[1].a = 1;
        uint256 r = g.ps[(g.ps[1].a = 7) - 6].a;
        return (r, g.ps[1].a, g.x);
    }
    function receiverReadWrite() external pure returns (uint256, uint256, uint256) {
        uint256[] memory a = fresh();
        uint256 r = a.at((a[2] = 7) - 5);
        return (r, a[2], a[3]);
    }
    function receiverRepoint() external pure returns (uint256, uint256, uint256) {
        uint256[] memory a = fresh();
        uint256 r = a.at((a = new uint256[](4)).length - 1);
        return (r, a.length, a[3]);
    }
    function receiverWriteWrite() external pure returns (uint256, uint256, uint256) {
        uint256[] memory a = fresh();
        a.put((a[1] = 2), 3);
        return (a[1], a[2], a[3]);
    }
    function argumentReadWrite() external pure returns (uint256, uint256, uint256) {
        uint256[] memory a = fresh();
        uint256 r = Lists.at(a, (a[2] = 7) - 5);
        return (r, a[2], a[3]);
    }
    function keyThenWrite() external returns (uint256, uint256, uint256) {
        bytes memory k = "abc";
        keyed[k][uint8(k[0] = 0x7a)] = 5;
        return (keyed[bytes("abc")][122], keyed[bytes("zbc")][122], uint8(k[0]));
    }
    function keyThenRead() external returns (uint256, uint256, uint256) {
        bytes memory k = "abc";
        keyed[bytes("abc")][122] = 6;
        keyed[bytes("zbc")][122] = 8;
        uint256 r = keyed[k][uint8(k[0] = 0x7a)];
        return (r, uint8(k[0]), 0);
    }
    function lengthThenWrite() external pure returns (uint256, uint256, uint256) {
        uint256[] memory a = fresh();
        uint256 r = a.length + (a = new uint256[](4)).length;
        return (r, a.length, 0);
    }
    function valueThenWrite() external pure returns (uint256, uint256, uint256) {
        uint256[8] memory a;
        a[1] = 1;
        uint256 r = a[1] + (a[1] = 5) + a[1];
        return (r, a[1], 0);
    }
    function returnedList() external pure returns (uint256, uint256, uint256) {
        (uint256[] memory a, uint256 v) = pair();
        return (a[0], v, a[1]);
    }
    function pair() internal pure returns (uint256[] memory, uint256) {
        uint256[] memory a = fresh();
        return (a, a[0] = 5);
    }

    // A base that is no variable.
    function bumpAt(uint256[4] memory q) internal pure returns (uint256) { q[1] = 5; return 1; }
    function conditionalBaseCall(bool c) external pure returns (uint256, uint256, uint256) {
        uint256[4] memory a;
        uint256[4] memory b;
        b[1] = 3;
        uint256 r = (c ? a : b)[bumpAt(a)];
        return (r, a[1], b[1]);
    }
    function conditionalBaseRepoint(bool c) external pure returns (uint256, uint256, uint256) {
        uint256[] memory a = fresh();
        uint256[] memory b = fresh();
        uint256 r = (c ? a : b)[(a = new uint256[](4)).length - 1];
        return (r, a.length, b[3]);
    }
    function conditionalBaseTarget(bool c) external pure returns (uint256, uint256, uint256) {
        uint256[4] memory a;
        uint256[4] memory b;
        (c ? a : b)[(a[1] = 2)] = 3;
        return (a[1], a[2], b[2]);
    }
    function conditionalMemberBase(bool c) external pure returns (uint256, uint256, uint256) {
        S memory s;
        S memory t;
        t.arr[1] = 3;
        uint256 r = (c ? s : t).arr[(s.arr[1] = 5) - 4];
        return (r, s.arr[1], t.arr[1]);
    }
    function conditionalElementBase(bool c) external pure returns (uint256, uint256, uint256) {
        P[3] memory ps;
        P[3] memory qs;
        qs[1].a = 3;
        uint256 r = (c ? ps : qs)[(ps[1].a = 5) - 4].a;
        return (r, ps[1].a, qs[1].a);
    }
    function conditionalNestedBase(bool c) external pure returns (uint256, uint256, uint256) {
        uint256[4][4] memory m;
        m[2][1] = 3;
        uint256 r = (c ? m[1] : m[2])[(m[1][1] = 5) - 4];
        return (r, m[1][1], m[2][1]);
    }
    function conditionalBytesBase(bool c) external pure returns (uint256, uint256, uint256) {
        bytes memory x = "abcdefgh";
        bytes memory y = "ABCDEFGH";
        uint256 r = uint8((c ? x : y)[uint8(x[3] = 0x03)]);
        return (r, uint8(x[3]), uint8(y[3]));
    }
    function inlineArrayBase() external pure returns (uint256, uint256, uint256) {
        uint256[4] memory a;
        uint256[4] memory b;
        uint256 r = [a, b][(a[1] = 5) - 5][1];
        return (r, a[1], b[1]);
    }
    function structBase() external pure returns (uint256, uint256, uint256) {
        uint256[4] memory a;
        uint256 r = S(1, a).arr[(a[1] = 5) - 4];
        return (r, a[1], 0);
    }
    function structBaseDynamic() external pure returns (uint256, uint256, uint256) {
        uint256[] memory a = fresh();
        uint256 r = T(1, a).list[(a[1] = 5) - 4];
        return (r, a[1], 0);
    }
    function conversionBase() external pure returns (uint256, uint256, uint256) {
        string memory s = "abcdefgh";
        uint256 r = uint8(bytes(s)[uint8(bytes(s)[3] = 0x03)]);
        return (r, uint8(bytes(s)[3]), bytes(s).length);
    }
    function conditionalMemberRead(bool c) external pure returns (uint256, uint256, uint256) {
        P memory p = P(1, 2);
        P memory q = P(3, 4);
        uint256 r = (c ? p : q).a + (p.a = 7) + (c ? p : q).a;
        return (r, p.a, q.a);
    }
    function conditionalReceiver(bool c) external pure returns (uint256, uint256, uint256) {
        uint256[] memory a = fresh();
        uint256[] memory b = fresh();
        uint256 r = (c ? a : b).at((a[2] = 7) - 5);
        return (r, a[2], b[2]);
    }
}
