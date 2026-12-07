// SPDX-License-Identifier: MIT
pragma solidity ^0.8.24;

// Storage references the named layout could not bind in place
// (dynamic/non-box elements); slot storage matches EVM.

contract DynamicElement {
    struct D { uint64 id; string name; }
    D[] ds;
    constructor() { ds.push(D(1, "a")); ds.push(D(2, "b")); ds.push(D(3, "c")); }
    function setId(D storage d, uint64 x) internal { d.id = x; }
    function run() external returns (uint256) { setId(ds[2], 7); return ds.length * 100 + uint256(ds[0].id) * 10 + ds[2].id; }
}

contract NonBoxElement {
    struct O { uint64 id; uint64 v; }
    mapping(uint256 => O[3]) m;
    function setId(O storage o, uint64 x) internal { o.id = x; }
    function run() external returns (uint256) { setId(m[1][2], 4); return m[1][2].id; }
}

contract ReturnedRefPassedOn {
    struct S { uint256 a; uint256 b; uint256 c; }
    S single;
    S other;
    function pick(bool c) internal view returns (S storage) { return c ? single : other; }
    function touch(S storage s, uint256 v) internal { s.a = v; }
    function run() external returns (uint256) {
        other = S(0, 1, 4);
        touch(pick(false), 9);
        return other.a * 100 + other.b * 10 + other.c;
    }
}

contract ElementConditional {
    struct S { uint256 x; }
    S[] arr;
    constructor() { arr.push(S(1)); arr.push(S(2)); }
    function run(bool c) external returns (uint256) {
        S storage p = c ? arr[0] : arr[1];
        p.x = 50;
        return arr[0].x * 100 + arr[1].x;
    }
}

contract TupleDeclaration {
    struct S { uint256 x; }
    S s1;
    S s2;
    function run() external returns (uint256) {
        (S storage a, S storage b) = (s1, s2);
        a.x = 3;
        b.x = 4;
        return s1.x * 10 + s2.x;
    }
}

contract ReturnedRefWrite {
    struct S { uint256 x; uint256 y; }
    S s;
    function getS() internal view returns (S storage) { return s; }
    function run() external returns (uint256) {
        S storage r = getS();
        r.x = 7;
        return s.x;
    }
}
