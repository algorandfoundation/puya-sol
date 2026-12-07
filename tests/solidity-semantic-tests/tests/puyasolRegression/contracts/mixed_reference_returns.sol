// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

/// `return f(...)` that forwards a call's results into a return list whose memory results are not all held the
/// same way (a named result is a local that can alias; an unnamed result of an external function is the copy the
/// ABI encoder makes), and what solc returns when the results alias or are written after the body returned.

struct Point {
    uint256 x;
    uint64 y;
}

function freePair(uint256 n) pure returns (uint256[] memory a, uint160[] memory b) {
    a = new uint256[](n);
    b = new uint160[](n);
    for (uint256 i = 0; i < n; ++i) {
        a[i] = i + 1;
        b[i] = uint160(100 + i);
    }
}

library Pairs {
    function pair(uint256 n) internal pure returns (uint256[] memory a, uint160[] memory b) {
        (a, b) = freePair(n);
    }
}

contract MixedReferenceReturns {
    uint256[] stored;

    constructor() {
        stored.push(7);
        stored.push(8);
    }

    function pair(uint256 n) internal pure returns (uint256[] memory a, uint160[] memory b) {
        return freePair(n);
    }

    function pairPrivate(uint256 n) private pure returns (uint256[] memory, uint160[] memory) {
        return freePair(n);
    }

    function triple(uint256 n) internal pure returns (uint256[] memory a, uint256 k, uint160[] memory b) {
        (a, b) = freePair(n);
        k = n * 3;
    }

    function texts(uint256 n) internal pure returns (bytes memory b, string memory s) {
        b = new bytes(n);
        for (uint256 i = 0; i < n; ++i) b[i] = bytes1(uint8(65 + i));
        s = string(abi.encodePacked("<", b, ">"));
    }

    function shapes() internal pure returns (Point memory p, uint256[3] memory f) {
        p = Point(5, 6);
        f = [uint256(1), 2, 3];
    }

    function nested(uint256 n) internal pure returns (uint256[][] memory m, bytes[] memory q) {
        m = new uint256[][](n);
        q = new bytes[](n);
        for (uint256 i = 0; i < n; ++i) {
            m[i] = new uint256[](i + 1);
            m[i][i] = 10 + i;
            q[i] = new bytes(i);
        }
    }

    function withStorage() internal view returns (uint256[] storage s, uint256[] memory m) {
        s = stored;
        m = new uint256[](1);
        m[0] = 9;
    }

    // One result named, one not.
    function namedFirst(uint256 n) external pure returns (uint256[] memory a, uint160[] memory) { return pair(n); }
    function namedLast(uint256 n) external pure returns (uint256[] memory, uint160[] memory b) { return pair(n); }
    function fromPrivate(uint256 n) external pure returns (uint256[] memory a, uint160[] memory) { return pairPrivate(n); }
    function fromLibrary(uint256 n) external pure returns (uint256[] memory, uint160[] memory b) { return Pairs.pair(n); }
    function fromFree(uint256 n) external pure returns (uint256[] memory a, uint160[] memory) { return freePair(n); }
    function threeFirst(uint256 n) external pure returns (uint256[] memory a, uint256, uint160[] memory) { return triple(n); }
    function threeLast(uint256 n) external pure returns (uint256[] memory, uint256, uint160[] memory b) { return triple(n); }
    function threeMiddle(uint256 n) external pure returns (uint256[] memory, uint256 k, uint160[] memory) { return triple(n); }
    function textsFirst(uint256 n) external pure returns (bytes memory b, string memory) { return texts(n); }
    function textsLast(uint256 n) external pure returns (bytes memory, string memory s) { return texts(n); }
    function shapesFirst() external pure returns (Point memory p, uint256[3] memory) { return shapes(); }
    function shapesLast() external pure returns (Point memory, uint256[3] memory f) { return shapes(); }
    function nestedFirst(uint256 n) external pure returns (uint256[][] memory m, bytes[] memory) { return nested(n); }
    function nestedLast(uint256 n) external pure returns (uint256[][] memory, bytes[] memory q) { return nested(n); }
    function storageFirst() external view returns (uint256[] memory s, uint256[] memory) { return withStorage(); }
    function storageLast() external view returns (uint256[] memory, uint256[] memory m) { return withStorage(); }
    function chosen(bool first, uint256 n) external pure returns (uint256[] memory a, uint160[] memory) {
        return first ? pair(n) : pair(n + 1);
    }
    function chosenLiteral(bool first, uint256 n) external pure returns (uint256[] memory, uint160[] memory b) {
        return first ? pair(n) : (new uint256[](1), new uint160[](2));
    }

    // A public function is also called internally: its caller holds both results by reference.
    function shared(uint256 n) public pure returns (uint256[] memory a, uint160[] memory) { return pair(n); }
    function viaShared(uint256 n) external pure returns (uint256 total) {
        (uint256[] memory x, uint160[] memory y) = shared(n);
        x[0] = 50;
        total = x[0] + y[0] + x.length;
    }

    // A calldata result beside a memory one.
    function echo(bytes calldata d, uint256[] memory m) internal pure returns (bytes calldata, uint256[] memory) {
        return (d, m);
    }
    function calldataFirst(bytes calldata d, uint256 n) external pure returns (bytes memory b, uint256[] memory) {
        return echo(d, new uint256[](n));
    }
    function calldataLast(bytes calldata d, uint256 n) external pure returns (bytes memory, uint256[] memory a) {
        return echo(d, new uint256[](n));
    }

    // Both results are one object.
    function twice(uint256[] memory x) internal pure returns (uint256[] memory, uint256[] memory) {
        x[0] = 42;
        return (x, x);
    }
    function aliased(uint256[] memory x) external pure returns (uint256[] memory a, uint256[] memory) { return twice(x); }

    // A modifier writes the object after the body returned: solc encodes the results after it.
    modifier bump(uint256[] memory m) {
        _;
        m[0] = 99;
    }
    function lateUnnamed(uint256[] memory x) external pure bump(x) returns (uint256[] memory) { return x; }
    function lateNamed(uint256[] memory x) external pure bump(x) returns (uint256[] memory a) { return x; }
    function lateFirst(uint256[] memory x) external pure bump(x) returns (uint256[] memory a, uint256[] memory) { return twice(x); }
    function lateLast(uint256[] memory x) external pure bump(x) returns (uint256[] memory, uint256[] memory b) { return twice(x); }
    function lateBoth(uint256[] memory x) external pure bump(x) returns (uint256[] memory, uint256[] memory) { return twice(x); }
    function lateLiteral(uint256[] memory x) external pure bump(x) returns (uint256[] memory, uint256) { return (x, x[0]); }
}
