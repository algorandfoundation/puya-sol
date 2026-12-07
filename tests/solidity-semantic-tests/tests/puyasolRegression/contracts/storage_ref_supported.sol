// SPDX-License-Identifier: MIT
pragma solidity ^0.8.24;

// Storage references the named layout also supported: fixed-struct array elements read
// and written through a reference (read window), and a returned reference read in a
// view function, where a copy is exact.

contract ElementRead {
    struct O { uint64 id; uint64 v; }
    O[] os;
    constructor() { os.push(O(6, 1)); os.push(O(5, 2)); os.push(O(2, 3)); }
    function getId(O storage o) internal view returns (uint64) { return o.id; }
    function run() external view returns (uint256) { return uint256(getId(os[0])) * 100 + getId(os[1]) * 10 + getId(os[2]); }
}

contract ElementWrite {
    struct O { uint64 id; uint64 v; }
    O[] os;
    constructor() { os.push(O(6, 1)); os.push(O(5, 2)); os.push(O(2, 3)); }
    function setId(O storage o, uint64 x) internal { o.id = x; }
    function run() external returns (uint256) { setId(os[1], 9); return uint256(os[0].id) * 100 + os[1].id * 10 + os[2].id; }
}

contract ReturnedRefRead {
    struct S { uint256 x; uint256 y; }
    S s;
    constructor() { s.x = 3; }
    function getS() internal view returns (S storage) { return s; }
    function run() external view returns (uint256) { S storage r = getS(); return r.x; }
}
