// SPDX-License-Identifier: MIT
pragma solidity ^0.8.26;

struct TimingPair { uint256[] arr; uint256 n; }
struct TimingBytes { bytes data; uint256 n; }

contract TimingCallee {
    function firstS(TimingPair memory s) external pure returns (uint256) { return s.arr[0] * 100 + s.n; }
    function pair(uint256[][2] memory p) external pure returns (uint256) { return p[0][0] * 100 + p[1][0]; }
    function firstB(bytes memory b, bytes1 x) external pure returns (uint256) {
        return uint256(uint8(b[0])) * 1000 + uint8(x);
    }
}

contract TimingChild {
    uint256 public got;
    constructor(bytes memory b, bytes1 x) { got = uint256(uint8(b[0])) * 1000 + uint8(x); }
}

/// A memory variable that nothing else names is an operand of a struct constructor, an inline array, an external
/// call, `try`, `new`, an event or an error, and a later operand of the same consumer writes it. solc holds the
/// variable's reference and reads the object when the consumer runs, after the write.
contract CopyTiming {
    TimingCallee c;
    TimingPair stored;
    TimingPair[] list;
    event PairLogged(TimingPair s);
    event BytesLogged(bytes b, bytes1 x);
    error PairFailed(TimingPair s);
    error BytesFailed(bytes b, bytes1 x);

    function mk() external { c = new TimingCallee(); }

    function structToCall() external view returns (uint256) {
        uint256[] memory a = new uint256[](1);
        return c.firstS(TimingPair(a, a[0] = 5));
    }
    function structToStorage() external returns (uint256) {
        uint256[] memory a = new uint256[](1);
        stored = TimingPair(a, a[0] = 5);
        return stored.arr[0] * 100 + stored.n;
    }
    function structPushed() external returns (uint256) {
        uint256[] memory a = new uint256[](1);
        list.push(TimingPair(a, a[0] = 5));
        return list[list.length - 1].arr[0] * 100 + list[list.length - 1].n;
    }
    function structReturned() external pure returns (TimingPair memory) {
        uint256[] memory a = new uint256[](1);
        return TimingPair(a, a[0] = 5);
    }
    function inlineArrayToCall() external view returns (uint256) {
        uint256[] memory a = new uint256[](1);
        uint256[] memory b = new uint256[](1);
        return c.pair([a, (a[0] = 5) == 5 ? b : b]);
    }
    function bytesToCall() external view returns (uint256) {
        bytes memory b = new bytes(2);
        return c.firstB(b, b[0] = 0x41);
    }
    function bytesToTry() external view returns (uint256) {
        bytes memory b = new bytes(2);
        try c.firstB(b, b[0] = 0x41) returns (uint256 r) { return r; } catch { return 1; }
    }
    function bytesToNew() external returns (uint256) {
        bytes memory b = new bytes(2);
        TimingChild k = new TimingChild(b, b[0] = 0x41);
        return k.got();
    }
    function bytesMemberToCall() external view returns (uint256) {
        TimingBytes memory s = TimingBytes(new bytes(2), 1);
        return c.firstB(s.data, s.data[0] = 0x41);
    }
    function structEvent() external returns (uint256) {
        uint256[] memory a = new uint256[](1);
        emit PairLogged(TimingPair(a, a[0] = 5));
        return 1;
    }
    function bytesEvent() external returns (uint256) {
        bytes memory b = new bytes(2);
        emit BytesLogged(b, b[0] = 0x41);
        return 1;
    }
    function structError() external pure {
        uint256[] memory a = new uint256[](1);
        revert PairFailed(TimingPair(a, a[0] = 5));
    }
    function bytesError() external pure {
        bytes memory b = new bytes(2);
        revert BytesFailed(b, b[0] = 0x41);
    }
    // Controls: the variable passed alone, and the write before the operand.
    function alone() external view returns (uint256) {
        bytes memory b = new bytes(2);
        b[0] = 0x41;
        return c.firstB(b, 0x42);
    }
    function writtenFirst() external view returns (uint256) {
        uint256[] memory a = new uint256[](1);
        uint256 n = a[0] = 5;
        return c.firstS(TimingPair(a, n));
    }
}

/// A public library function runs on copies of its arguments (a DELEGATECALL): a struct constructor or an inline
/// array is a fresh object, but what its members point at is the caller's.
library FreshAliasLibrary {
    struct Wrapped { uint256[] xs; }

    function bumpStruct(Wrapped memory w) public returns (uint256) {
        w.xs[0] = 99;
        return w.xs.length;
    }
    function bumpNested(uint256[][1] memory w) public returns (uint256) {
        w[0][0] = 77;
        return w[0].length;
    }
    function bumpPlain(uint256[] memory xs) public returns (uint256) {
        xs[0] = 55;
        return xs.length;
    }
    function member(Wrapped memory w) public returns (uint256[] memory) { return w.xs; }
    function same(uint256[] memory xs) public returns (uint256[] memory) { return xs; }
}

contract FreshAlias {
    function viaStruct() external returns (uint256, uint256) {
        uint256[] memory a = new uint256[](1);
        a[0] = 1;
        uint256 n = FreshAliasLibrary.bumpStruct(FreshAliasLibrary.Wrapped(a));
        return (n, a[0]);
    }
    function viaInlineArray() external returns (uint256, uint256) {
        uint256[] memory a = new uint256[](1);
        a[0] = 1;
        uint256 n = FreshAliasLibrary.bumpNested([a]);
        return (n, a[0]);
    }
    function viaStructBig() external returns (uint256, uint256) {
        uint256[] memory a = new uint256[](200);
        a[0] = 1;
        uint256 n = FreshAliasLibrary.bumpStruct(FreshAliasLibrary.Wrapped(a));
        return (n, a[0]);
    }
    function viaInlineArrayBig() external returns (uint256, uint256) {
        uint256[] memory a = new uint256[](200);
        a[0] = 1;
        uint256 n = FreshAliasLibrary.bumpNested([a]);
        return (n, a[0]);
    }
    function viaStructAliased() external returns (uint256, uint256) {
        uint256[] memory a = new uint256[](1);
        uint256[] memory b = a;
        b[0] = 1;
        uint256 n = FreshAliasLibrary.bumpStruct(FreshAliasLibrary.Wrapped(a));
        return (n, b[0]);
    }
    function viaMemberResultBig() external returns (uint256, uint256) {
        uint256[] memory a = new uint256[](200);
        a[0] = 1;
        uint256[] memory r = FreshAliasLibrary.member(FreshAliasLibrary.Wrapped(a));
        r[0] = 44;
        return (r[0], a[0]);
    }
    // Controls: the variable passed itself, a result that is the argument.
    function viaPlain() external returns (uint256, uint256) {
        uint256[] memory a = new uint256[](200);
        a[0] = 1;
        uint256 n = FreshAliasLibrary.bumpPlain(a);
        return (n, a[0]);
    }
    function viaResultBig() external returns (uint256, uint256) {
        uint256[] memory a = new uint256[](200);
        a[0] = 1;
        uint256[] memory r = FreshAliasLibrary.same(a);
        r[0] = 44;
        return (r[0], a[0]);
    }
}

/// A storage array assigned to a memory destination, or returned beside other components. Via-IR solc copies it
/// at the write, after the destination's index ran; legacy solc where it is evaluated. A returned tuple copies it
/// at the return, after every component ran (both pipelines). The free-memory pointer shows where the copy ran.
contract HeldStorageSource {
    uint256[] arr;

    function init() external { arr.push(1); arr.push(2); }
    function freePointer() internal pure returns (uint256 p) { assembly { p := mload(0x40) } }

    function indexAfterSource() external view returns (uint256) {
        uint256[][] memory m = new uint256[][](1);
        uint256 base = freePointer();
        m[freePointer() - base] = arr;
        return m[0][1];
    }
    function tupleAfterSource() external view returns (uint256[] memory, uint256) {
        uint256 base = freePointer();
        return (arr, freePointer() - base);
    }
}
