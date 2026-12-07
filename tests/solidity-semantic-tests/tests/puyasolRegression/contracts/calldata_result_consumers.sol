// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

/// A calldata result of an internal call, used where a memory object is needed.
contract CalldataResults {
    struct S { bytes b; uint256 n; }
    struct Holder { uint256[] a; uint256 n; }

    function echo(bytes calldata d) internal pure returns (bytes calldata) { return d; }
    function echoArr(uint256[] calldata d) internal pure returns (uint256[] calldata) { return d; }
    function echoS(S calldata s) internal pure returns (S calldata) { return s; }
    function pairOf(bytes calldata d, uint256[] memory m) internal pure returns (bytes calldata, uint256[] memory) {
        return (d, m);
    }
    function three(uint256[] calldata d, bytes calldata e) internal pure returns (uint256[] calldata, uint256, bytes calldata) {
        return (d, 7, e);
    }
    function setFirst(uint256[] memory a) internal pure returns (uint256) { a[0] = 5; return a[0] + a.length; }

    function retOne(bytes calldata d) external pure returns (bytes memory) { return echo(d); }
    function retArr(uint256[] calldata d) external pure returns (uint256[] memory) { return echoArr(d); }
    function retStruct(S calldata s) external pure returns (S memory) { return echoS(s); }
    function retPair(bytes calldata d, uint256 n) external pure returns (bytes memory, uint256[] memory) {
        return pairOf(d, new uint256[](n));
    }
    function retPairNamed(bytes calldata d, uint256 n) external pure returns (bytes memory b, uint256[] memory) {
        return pairOf(d, new uint256[](n));
    }
    function retThree(uint256[] calldata d, bytes calldata e) external pure returns (uint256[] memory, uint256, bytes memory) {
        return three(d, e);
    }
    function assignedResults(bytes calldata d, uint256 n) external pure returns (bytes memory b, uint256[] memory a) {
        (b, a) = pairOf(d, new uint256[](n));
        b[0] = 0x7a;
    }
    function declared(bytes calldata d, uint256 n) external pure returns (uint256) {
        (bytes memory b, uint256[] memory a) = pairOf(d, new uint256[](n));
        b[0] = 0x7a;
        return uint256(uint8(b[0])) * 100 + b.length * 10 + a.length;
    }
    function declaredOne(uint256[] calldata d) external pure returns (uint256) {
        uint256[] memory a = echoArr(d);
        a[0] = 9;
        return a[0] * 100 + a.length * 10 + d[0];
    }
    function assigned(uint256[] calldata d) external pure returns (uint256) {
        uint256[] memory a;
        a = echoArr(d);
        a[0] = 9;
        return a[0] * 100 + a.length * 10 + d[0];
    }
    function argument(uint256[] calldata d) external pure returns (uint256) { return setFirst(echoArr(d)) * 10 + d[0]; }
    function member(bytes calldata d) external pure returns (uint256) {
        S memory s;
        s.b = echo(d);
        s.b[0] = 0x41;
        return uint256(uint8(s.b[0])) * 10 + s.b.length;
    }
    function constructed(bytes calldata d) external pure returns (uint256) {
        S memory s = S(echo(d), 3);
        s.b[0] = 0x41;
        return uint256(uint8(s.b[0])) * 100 + s.b.length * 10 + s.n;
    }
    function element(uint256[] calldata d) external pure returns (uint256) {
        uint256[][] memory aa = new uint256[][](2);
        aa[1] = echoArr(d);
        aa[1][0] = 6;
        return aa[1][0] * 100 + aa[1].length * 10 + d[0];
    }
    function held(uint256[] calldata d) external pure returns (uint256) {
        Holder memory h = Holder(echoArr(d), 2);
        h.a[0] = 8;
        return h.a[0] * 100 + h.a.length * 10 + d[0];
    }
    function conditional(uint256[] calldata d, bool c) external pure returns (uint256) {
        uint256[] memory a = c ? echoArr(d) : new uint256[](1);
        a[0] = 3;
        return a[0] * 10 + a.length;
    }
    function inner(bytes calldata d) internal pure returns (bytes memory) { return echo(d); }
    function viaInner(bytes calldata d) external pure returns (bytes memory r) { r = inner(d); r[0] = 0x41; }
    function structLocal(S calldata s) external pure returns (uint256) {
        S memory m = echoS(s);
        m.n = 7;
        m.b[0] = 0x42;
        return m.n * 1000 + uint256(uint8(m.b[0])) * 10 + m.b.length;
    }
    function hashed(bytes calldata d) external pure returns (bytes32) { return keccak256(echo(d)); }
    function encoded(uint256[] calldata d) external pure returns (bytes memory) { return abi.encode(echoArr(d), uint256(1)); }
    function slice(bytes calldata d) external pure returns (bytes memory) { return echo(d[1:3]); }
}
