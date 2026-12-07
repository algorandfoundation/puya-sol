// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// A copy between two places in storage of which one lies inside the other: only a recursive struct type allows it.
// solc (0.8.39) stores an assigned value of such a type through a check at run time: a destination that holds its
// source takes the source as it was before the copy. Any other copy runs in place: the destination array's new
// length is stored, the elements past it are cleared and the elements are copied from the first up, each struct
// member by member; `push(x)` stores the new length before it copies x. A source that contains its destination is
// copied without end: the call runs out of gas.
// Each contract takes a tree (`load`), makes one such copy and answers the whole tree.

// A tree is passed and answered as a list of numbers below 2^16, two bytes each, the high byte first.
abstract contract Listing {
    function number(bytes memory list, uint256 pos) internal pure returns (uint256) {
        return (uint256(uint8(list[2 * pos])) << 8) | uint8(list[2 * pos + 1]);
    }

    function setNumber(bytes memory list, uint256 pos, uint256 value) internal pure {
        list[2 * pos] = bytes1(uint8(value >> 8));
        list[2 * pos + 1] = bytes1(uint8(value));
    }
}

// A node is `v` and its children `x`. The list, depth first: a node's value, the number of its children, then
// each child.
abstract contract TreeStore is Listing {
    struct S { uint16 v; S[] x; }
    S s;

    function load(bytes memory flat) external returns (bytes memory) {
        delete s;
        put(s, flat, 0);
        return listed();
    }

    function put(S storage node, bytes memory flat, uint256 pos) internal returns (uint256) {
        node.v = uint16(number(flat, pos++));
        uint256 count = number(flat, pos++);
        for (uint256 i = 0; i < count; i++) pos = put(node.x.push(), flat, pos);
        return pos;
    }

    function listed() internal view returns (bytes memory out) {
        out = new bytes(2 * size(s));
        fill(s, out, 0);
    }

    function size(S storage node) internal view returns (uint256 entries) {
        entries = 2;
        for (uint256 i = 0; i < node.x.length; i++) entries += size(node.x[i]);
    }

    function fill(S storage node, bytes memory out, uint256 pos) internal view returns (uint256) {
        setNumber(out, pos++, node.v);
        setNumber(out, pos++, node.x.length);
        for (uint256 i = 0; i < node.x.length; i++) pos = fill(node.x[i], out, pos);
        return pos;
    }
}

contract Tree is TreeStore {
    // The source inside the destination.
    function arrayFromChild(uint256 i) external returns (bytes memory) {
        s.x = s.x[i].x;
        return listed();
    }

    function arrayFromGrandchild(uint256 i, uint256 j) external returns (bytes memory) {
        s.x = s.x[i].x[j].x;
        return listed();
    }

    function rootFromChild(uint256 i) external returns (bytes memory) {
        s = s.x[i];
        return listed();
    }

    function childFromGrandchild(uint256 i, uint256 j) external returns (bytes memory) {
        s.x[i] = s.x[i].x[j];
        return listed();
    }

    function childArrayFromGrandchild(uint256 i, uint256 j) external returns (bytes memory) {
        s.x[i].x = s.x[i].x[j].x;
        return listed();
    }

    function throughPointers(uint256 i) external returns (bytes memory) {
        S storage root = s;
        S[] storage inner = s.x[i].x;
        root.x = inner;
        return listed();
    }

    function chosen(uint256 i, bool inner) external returns (bytes memory) {
        s.x = inner ? s.x[i].x : s.x;
        return listed();
    }

    // Neither inside the other.
    function childFromNephew(uint256 i, uint256 j, uint256 k) external returns (bytes memory) {
        s.x[i] = s.x[j].x[k];
        return listed();
    }

    // The destination inside the source.
    function childArrayFromRoot(uint256 i) external returns (bytes memory) {
        s.x[i].x = s.x;
        return listed();
    }

    function childFromRoot(uint256 i) external returns (bytes memory) {
        s.x[i] = s;
        return listed();
    }
}

contract TreePush is TreeStore {
    // The pushed value contains the array.
    function pushRoot() external returns (bytes memory) {
        s.x.push(s);
        return listed();
    }

    function pushRootIntoChild(uint256 i) external returns (bytes memory) {
        s.x[i].x.push(s);
        return listed();
    }

    function pushChildIntoItself(uint256 i) external returns (bytes memory) {
        s.x[i].x.push(s.x[i]);
        return listed();
    }

    function pushedRoot() external returns (bytes memory) {
        s.x.push() = s;
        return listed();
    }

    // It does not: the array's last element, found through the length the push changes.
    function pushLast() external returns (bytes memory) {
        s.x.push(s.x[s.x.length - 1]);
        return listed();
    }
}

// The same copies as components of a tuple assignment, which stores its components from the last to the first.
// solc warns about the two copies of twoFromChild (7238): the second reads what the first has stored.
contract TreeTuple is TreeStore {
    uint256 marker;

    function arrayFromChild(uint256 i) external returns (bytes memory) {
        (s.x, marker) = (s.x[i].x, 7);
        return listed();
    }

    function rootFromChild(uint256 i) external returns (bytes memory) {
        (marker, s) = (7, s.x[i]);
        return listed();
    }

    function twoFromChild(uint256 i, uint256 j) external returns (bytes memory) {
        (s.x[j].x, s.x) = (s.x[i].x, s.x[i].x);
        return listed();
    }
}

// The array member before the value.
contract ArrayFirst is Listing {
    struct R { R[] x; uint16 v; }
    R r;

    function load(bytes memory flat) external returns (bytes memory) {
        delete r;
        put(r, flat, 0);
        return listed();
    }

    function put(R storage node, bytes memory flat, uint256 pos) internal returns (uint256) {
        node.v = uint16(number(flat, pos++));
        uint256 count = number(flat, pos++);
        for (uint256 i = 0; i < count; i++) pos = put(node.x.push(), flat, pos);
        return pos;
    }

    function listed() internal view returns (bytes memory out) {
        out = new bytes(2 * size(r));
        fill(r, out, 0);
    }

    function size(R storage node) internal view returns (uint256 entries) {
        entries = 2;
        for (uint256 i = 0; i < node.x.length; i++) entries += size(node.x[i]);
    }

    function fill(R storage node, bytes memory out, uint256 pos) internal view returns (uint256) {
        setNumber(out, pos++, node.v);
        setNumber(out, pos++, node.x.length);
        for (uint256 i = 0; i < node.x.length; i++) pos = fill(node.x[i], out, pos);
        return pos;
    }

    function rootFromChild(uint256 i) external returns (bytes memory) {
        r = r.x[i];
        return listed();
    }

    function childFromGrandchild(uint256 i, uint256 j) external returns (bytes memory) {
        r.x[i] = r.x[i].x[j];
        return listed();
    }
}

// Two arrays of children in a fixed array. The list: a node's value, then for each of the two arrays its number
// of children and each child.
contract FixedPair is Listing {
    struct Q { uint16 v; Q[][2] y; }
    Q q;

    function load(bytes memory flat) external returns (bytes memory) {
        delete q;
        put(q, flat, 0);
        return listed();
    }

    function put(Q storage node, bytes memory flat, uint256 pos) internal returns (uint256) {
        node.v = uint16(number(flat, pos++));
        for (uint256 k = 0; k < 2; k++) {
            uint256 count = number(flat, pos++);
            for (uint256 i = 0; i < count; i++) pos = put(node.y[k].push(), flat, pos);
        }
        return pos;
    }

    function listed() internal view returns (bytes memory out) {
        out = new bytes(2 * size(q));
        fill(q, out, 0);
    }

    function size(Q storage node) internal view returns (uint256 entries) {
        entries = 3;
        for (uint256 k = 0; k < 2; k++)
            for (uint256 i = 0; i < node.y[k].length; i++) entries += size(node.y[k][i]);
    }

    function fill(Q storage node, bytes memory out, uint256 pos) internal view returns (uint256) {
        setNumber(out, pos++, node.v);
        for (uint256 k = 0; k < 2; k++) {
            setNumber(out, pos++, node.y[k].length);
            for (uint256 i = 0; i < node.y[k].length; i++) pos = fill(node.y[k][i], out, pos);
        }
        return pos;
    }

    function pairFromChild(uint256 k, uint256 i) external returns (bytes memory) {
        q.y = q.y[k][i].y;
        return listed();
    }

    function arrayFromChild(uint256 to, uint256 k, uint256 i, uint256 from) external returns (bytes memory) {
        q.y[to] = q.y[k][i].y[from];
        return listed();
    }

    function rootFromChild(uint256 k, uint256 i) external returns (bytes memory) {
        q = q.y[k][i];
        return listed();
    }
}

// Children in an array of arrays. The list: a node's value, the number of rows, then for each row its number of
// children and each child.
contract Rows is Listing {
    struct N { uint16 v; N[][] z; }
    N n;

    function load(bytes memory flat) external returns (bytes memory) {
        delete n;
        put(n, flat, 0);
        return listed();
    }

    function put(N storage node, bytes memory flat, uint256 pos) internal returns (uint256) {
        node.v = uint16(number(flat, pos++));
        uint256 rows = number(flat, pos++);
        for (uint256 k = 0; k < rows; k++) {
            N[] storage row = node.z.push();
            uint256 count = number(flat, pos++);
            for (uint256 i = 0; i < count; i++) pos = put(row.push(), flat, pos);
        }
        return pos;
    }

    function listed() internal view returns (bytes memory out) {
        out = new bytes(2 * size(n));
        fill(n, out, 0);
    }

    function size(N storage node) internal view returns (uint256 entries) {
        entries = 2 + node.z.length;
        for (uint256 k = 0; k < node.z.length; k++)
            for (uint256 i = 0; i < node.z[k].length; i++) entries += size(node.z[k][i]);
    }

    function fill(N storage node, bytes memory out, uint256 pos) internal view returns (uint256) {
        setNumber(out, pos++, node.v);
        setNumber(out, pos++, node.z.length);
        for (uint256 k = 0; k < node.z.length; k++) {
            setNumber(out, pos++, node.z[k].length);
            for (uint256 i = 0; i < node.z[k].length; i++) pos = fill(node.z[k][i], out, pos);
        }
        return pos;
    }

    function rowsFromChild(uint256 k, uint256 i) external returns (bytes memory) {
        n.z = n.z[k][i].z;
        return listed();
    }

    function rowFromChild(uint256 to, uint256 k, uint256 i, uint256 from) external returns (bytes memory) {
        n.z[to] = n.z[k][i].z[from];
        return listed();
    }

    function pushRow(uint256 k) external returns (bytes memory) {
        n.z.push(n.z[k]);
        return listed();
    }

    function pushRoot(uint256 k) external returns (bytes memory) {
        n.z[k].push(n);
        return listed();
    }
}

// Two arrays of children around the value. The list: a node's value, the number of children in `a` and each,
// then the number in `b` and each.
contract TwoArrays is Listing {
    struct D { D[] a; uint16 v; D[] b; }
    D d;

    function load(bytes memory flat) external returns (bytes memory) {
        delete d;
        put(d, flat, 0);
        return listed();
    }

    function put(D storage node, bytes memory flat, uint256 pos) internal returns (uint256) {
        node.v = uint16(number(flat, pos++));
        uint256 count = number(flat, pos++);
        for (uint256 i = 0; i < count; i++) pos = put(node.a.push(), flat, pos);
        count = number(flat, pos++);
        for (uint256 i = 0; i < count; i++) pos = put(node.b.push(), flat, pos);
        return pos;
    }

    function listed() internal view returns (bytes memory out) {
        out = new bytes(2 * size(d));
        fill(d, out, 0);
    }

    function size(D storage node) internal view returns (uint256 entries) {
        entries = 3;
        for (uint256 i = 0; i < node.a.length; i++) entries += size(node.a[i]);
        for (uint256 i = 0; i < node.b.length; i++) entries += size(node.b[i]);
    }

    function fill(D storage node, bytes memory out, uint256 pos) internal view returns (uint256) {
        setNumber(out, pos++, node.v);
        setNumber(out, pos++, node.a.length);
        for (uint256 i = 0; i < node.a.length; i++) pos = fill(node.a[i], out, pos);
        setNumber(out, pos++, node.b.length);
        for (uint256 i = 0; i < node.b.length; i++) pos = fill(node.b[i], out, pos);
        return pos;
    }

    function rootFromB(uint256 i) external returns (bytes memory) {
        d = d.b[i];
        return listed();
    }

    function aFromOwnB(uint256 i) external returns (bytes memory) {
        d.a = d.a[i].b;
        return listed();
    }
}
