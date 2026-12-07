// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

/// Public library functions run in place (on EVM a DELEGATECALL: the callee has memory of its own, arguments and
/// results cross as ABI data) with memory objects too large for one AVM value. On EVM each argument and each result
/// is an object of its own, sharing nothing: `return (a, a)` gives two arrays, as does a struct or an array whose
/// members point at one array, and the caller's argument is not changed by the callee.
library Tables {
    struct Grid {
        uint256[256] p;
        uint256[256] q;
        uint8 tag;
        bool flag;
    }

    function big() external pure returns (uint256[256] memory a) {
        a[3] = 7;
        a[255] = 9;
    }

    function echo(uint256[256] memory x) external pure returns (uint256[256] memory) {
        x[0] = 5;
        return x;
    }

    function pair() external pure returns (uint256[256] memory a, uint256 n) {
        a[1] = 11;
        n = 256;
    }

    function small() external pure returns (uint256[8] memory a) {
        a[3] = 7;
    }

    function twin() external pure returns (uint256[256] memory a, uint256[256] memory b) {
        a[0] = 1;
        b = a;
    }

    function shared() external pure returns (Grid memory g) {
        g.p[0] = 1;
        g.q = g.p;
        g.tag = 9;
        g.flag = true;
    }

    function rows() external pure returns (uint256[][] memory r) {
        r = new uint256[][](2);
        r[0] = new uint256[](150);
        r[1] = r[0];
        r[0][149] = 8;
    }

    function twinBytes() external pure returns (bytes memory a, bytes memory b) {
        a = new bytes(5000);
        a[4999] = 0x03;
        b = a;
    }

    function both(uint256[256] memory x, uint256[256] memory y) external pure returns (uint256) {
        x[0] = 5;
        return y[0];
    }

    function last(uint256[] memory x) external pure returns (uint256) {
        x[0] = 1;
        return x[x.length - 1] + x.length;
    }

    function lastByte(bytes memory b) external pure returns (uint8, uint256) {
        b[0] = 0x01;
        return (uint8(b[b.length - 1]), b.length);
    }

    function touchGrid(Grid memory g) external pure returns (uint256) {
        g.p[0] = 5;
        return g.q[0] + g.tag;
    }

    function sumEnds(uint256[][] memory x) external pure returns (uint256) {
        x[0][0] = 9;
        return x[1][0] + x[1][199] + x.length;
    }
}

contract LibraryMemoryCopies {
    using Tables for uint256[256];

    function direct(uint256 i) external pure returns (uint256) {
        return Tables.big()[i];
    }

    function viaLocal(uint256 i) external pure returns (uint256) {
        uint256[256] memory a = Tables.big();
        return a[i];
    }

    function viaInternal(uint256 i) external pure returns (uint256) {
        return bigHere()[i];
    }

    function bigHere() internal pure returns (uint256[256] memory) {
        return Tables.big();
    }

    function copies() external pure returns (uint256, uint256) {
        uint256[256] memory a = Tables.big();
        a[3] = 99;
        uint256[256] memory b = Tables.big();
        return (a[3], b[3]);
    }

    function echoed() external pure returns (uint256, uint256) {
        uint256[256] memory a = Tables.big();
        uint256[256] memory b = Tables.echo(a);
        return (a[0], b[0]);
    }

    function boundCall() external pure returns (uint256, uint256, uint256) {
        uint256[256] memory a;
        a[1] = 2;
        uint256[256] memory b = a.echo();
        return (a[0], b[0], b[1]);
    }

    function tuple() external pure returns (uint256, uint256) {
        (uint256[256] memory a, uint256 n) = Tables.pair();
        return (a[1], n);
    }

    function smallDirect(uint256 i) external pure returns (uint256) {
        return Tables.small()[i];
    }

    function twins() external pure returns (uint256, uint256) {
        (uint256[256] memory a, uint256[256] memory b) = Tables.twin();
        a[0] = 2;
        return (a[0], b[0]);
    }

    function sharedMembers() external pure returns (uint256, uint256, uint8, bool) {
        Tables.Grid memory g = Tables.shared();
        g.p[0] = 2;
        return (g.p[0], g.q[0], g.tag, g.flag);
    }

    function sharedRows() external pure returns (uint256, uint256, uint256) {
        uint256[][] memory r = Tables.rows();
        r[0][0] = 1;
        return (r[1][0], r[1][149], r.length);
    }

    function sharedBytes() external pure returns (uint8, uint8, uint256) {
        (bytes memory a, bytes memory b) = Tables.twinBytes();
        a[0] = 0x01;
        return (uint8(b[0]), uint8(b[4999]), b.length);
    }

    function sameArgument() external pure returns (uint256, uint256) {
        uint256[256] memory a;
        uint256 seen = Tables.both(a, a);
        return (seen, a[0]);
    }

    function dynamicArgument() external pure returns (uint256, uint256) {
        uint256[] memory a = new uint256[](200);
        a[199] = 3;
        uint256 r = Tables.last(a);
        return (r, a[0]);
    }

    function bytesArgument() external pure returns (uint8, uint256, uint8) {
        bytes memory b = new bytes(5000);
        b[4999] = 0x07;
        (uint8 tail, uint256 length) = Tables.lastByte(b);
        return (tail, length, uint8(b[0]));
    }

    function structArgument() external pure returns (uint256, uint256, uint256) {
        Tables.Grid memory g;
        g.p[0] = 1;
        g.q = g.p;
        g.tag = 3;
        uint256 seen = Tables.touchGrid(g);
        return (seen, g.p[0], g.q[0]);
    }

    function nestedArgument() external pure returns (uint256, uint256) {
        uint256[][] memory a = new uint256[][](3);
        a[0] = new uint256[](200);
        a[1] = a[0];
        a[2] = new uint256[](1);
        a[0][199] = 7;
        uint256 seen = Tables.sumEnds(a);
        return (seen, a[0][0]);
    }
}
