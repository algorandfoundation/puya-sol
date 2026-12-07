// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;
// storage-returning internal pointers picked from mixed candidates
// (array element, plain state, mapping entry, struct member).
contract StorageFnPointerReturns {
    struct S { uint128 a; uint256[] xs; }
    S plain;
    S[] arr;
    mapping(uint256 => S) m;
    uint256[][] nested;
    uint256[] flat;

    function fromArr(uint256 i) internal view returns (S storage) { return arr[i]; }
    function fromPlain(uint256) internal view returns (S storage) { return plain; }
    function fromMap(uint256 k) internal view returns (S storage) { return m[k]; }
    function inner(uint256 i) internal view returns (uint256[] storage) { return nested[i]; }
    function outer(uint256) internal view returns (uint256[] storage) { return flat; }
    function viaMember(uint256 i) internal view returns (uint256[] storage) { return arr[i].xs; }

    function setup() external {
        arr.push(); arr.push();
        nested.push(); nested.push();
    }
    function pick(uint256 which, uint256 i, uint128 v) external returns (uint128, uint128, uint128, uint128) {
        function(uint256) internal view returns (S storage) f =
            which == 0 ? fromArr : which == 1 ? fromPlain : fromMap;
        S storage s = f(i);
        s.a += v;
        s.xs.push(v);
        return (arr[i].a, plain.a, m[i].a, uint128(s.xs.length));
    }
    function pickArray(uint256 which, uint256 i, uint256 v) external returns (uint256, uint256, uint256) {
        function(uint256) internal view returns (uint256[] storage) g =
            which == 0 ? inner : which == 1 ? outer : viaMember;
        g(i).push(v);
        return (nested[i].length, flat.length, arr[i].xs.length);
    }
    function(uint256) internal view returns (S storage) stored;
    function storedPick(uint256 which, uint256 i) external returns (uint128) {
        stored = which == 0 ? fromArr : fromPlain;
        stored(i).a += 7;
        return stored(i).a;
    }
}
