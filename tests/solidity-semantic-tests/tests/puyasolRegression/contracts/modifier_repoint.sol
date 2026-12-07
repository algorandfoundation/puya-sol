// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

/// A body under a modifier that runs it twice assigns to its own parameters.
/// solc's legacy pipeline keeps parameters and return variables in fixed
/// slots, so the second run sees the first run's assignments and the return
/// variable keeps accumulating; the IR pipeline re-passes the original
/// arguments and resets the return variables for each run.
contract ModifierRepoint {
    struct S {
        uint256 x;
    }

    S s1;
    S s2;
    uint256[] stored;

    modifier twice() {
        _;
        _;
    }

    modifier thrice() {
        for (uint256 i = 0; i < 3; i++) {
            _;
        }
    }

    constructor() {
        s1.x = 11;
        s2.x = 22;
        stored.push(5);
    }

    /// Value parameter (solc's own example): legacy 1, via-IR 0.
    function val(uint256 a) public pure twice returns (uint256 r) {
        r = a++;
    }

    /// Memory parameter re-pointed to a fresh array.
    function mem(uint256[] memory a) public pure twice returns (uint256 r) {
        r += a.length * 100 + (a.length > 0 ? a[0] : 0);
        a = new uint256[](3);
        a[0] = 7;
    }

    /// Memory struct parameter re-pointed.
    function memStruct(S memory v) public pure twice returns (uint256 r) {
        r += v.x;
        v = S(40);
    }

    /// Memory contents written, pointer kept: the object is shared either way.
    function fill(uint256[] memory a) public pure twice returns (uint256 r) {
        r += a[0];
        a[0] += 1;
    }

    /// Re-pointing under a loop modifier.
    function memLoop(uint256[] memory a) public pure thrice returns (uint256 r) {
        r += a.length;
        a = new uint256[](a.length + 1);
    }

    /// Storage pointer parameter re-pointed (internal function with a modifier).
    function storPtr(S storage s) internal twice returns (uint256 r) {
        r += s.x;
        s = s2;
    }

    function stor() public returns (uint256) {
        return storPtr(s1);
    }

    /// Re-pointed through inline assembly.
    function asmRepoint(uint256[] memory a, uint256[] memory b) public pure twice returns (uint256 r) {
        r += a.length;
        assembly {
            a := b
        }
    }

    /// Calldata parameter re-pointed to another calldata array.
    function cd(uint256[] calldata a, uint256[] calldata b) external pure twice returns (uint256 r) {
        r += a.length;
        a = b;
    }

    /// A plain internal call re-points its calldata parameter: the caller's reference stays.
    function callee(uint256[] calldata a, uint256[] calldata b) internal pure returns (uint256) {
        a = b;
        return a.length;
    }

    function caller(uint256[] calldata a, uint256[] calldata b) external pure returns (uint256) {
        uint256 inner = callee(a, b);
        return inner * 10 + a.length;
    }
}
