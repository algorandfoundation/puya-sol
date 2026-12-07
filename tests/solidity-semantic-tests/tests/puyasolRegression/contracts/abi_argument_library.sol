// SPDX-License-Identifier: MIT
pragma solidity ^0.8.26;

/// Public library functions (reached by DELEGATECALL: they receive copies made when the call is encoded) whose
/// memory parameter is held by pointer in the callee (aliased, written), a library calling a
/// library, a struct parameter; external function pointers taking bytes; a string converted from bytes.
library AbiLibraryFunctions {
    function pw(uint256[] memory a, uint256 b) public pure returns (uint256) { uint256[] memory x = a; x[0] += 0; return a[0] * 100 + b; }
    function pmut(uint256[] memory a, uint256 b) public pure returns (uint256) { a[0] += 10; return a[0] * 100 + b; }
    function chain(uint256[] memory a, uint256 b) public pure returns (uint256) { return pw(a, b) + 1; }
    function ps(S memory s, uint256 b) public pure returns (uint256) { S memory t = s; t.x += 0; return s.x * 100 + b; }
    struct S { uint256 x; uint256[] list; }
}

contract AbiLibraryTarget {
    function hb(bytes memory x, uint256 b) external pure returns (uint256) { return uint256(uint8(x[0])) * 100 + b; }
    function hs(string memory x, uint256 b) external pure returns (uint256) { return uint256(uint8(bytes(x)[0])) * 100 + b; }
}

contract AbiArgumentLibrary {
    AbiLibraryTarget d;
    function mk() external { d = new AbiLibraryTarget(); }
    function one() internal pure returns (uint256[] memory a) { a = new uint256[](1); a[0] = 1; }
    function idArr(uint256[] memory a) internal pure returns (uint256[] memory) { return a; }
    function mut(uint256[] memory a) internal pure returns (uint256) { a[0] = 7; return 5; }
    function idB(bytes memory x) internal pure returns (bytes memory) { return x; }
    function mutB(bytes memory x) internal pure returns (uint256) { x[0] = 0x07; return 5; }
    function mutS(AbiLibraryFunctions.S memory s) internal pure returns (uint256) { s.x = 7; return 5; }
    function idS(AbiLibraryFunctions.S memory s) internal pure returns (AbiLibraryFunctions.S memory) { return s; }

    function pwDirect() external pure returns (uint256) { uint256[] memory a = one(); return AbiLibraryFunctions.pw(a, mut(a)); }
    function pwCall() external pure returns (uint256) { uint256[] memory a = one(); return AbiLibraryFunctions.pw(idArr(a), mut(a)); }
    // The callee writes its copy: the caller's array is untouched (a delegatecall copies its arguments).
    function pmutCopy() external pure returns (uint256) { uint256[] memory a = one(); uint256 r = AbiLibraryFunctions.pmut(a, 5); return r * 10 + a[0]; }
    function pmutCall() external pure returns (uint256) { uint256[] memory a = one(); uint256 r = AbiLibraryFunctions.pmut(idArr(a), mut(a)); return r * 10 + a[0]; }
    function chainCall() external pure returns (uint256) { uint256[] memory a = one(); return AbiLibraryFunctions.chain(idArr(a), mut(a)); }
    function psDirect() external pure returns (uint256) { AbiLibraryFunctions.S memory s; s.x = 1; s.list = new uint256[](1); return AbiLibraryFunctions.ps(s, mutS(s)); }
    function psCall() external pure returns (uint256) { AbiLibraryFunctions.S memory s; s.x = 1; s.list = new uint256[](1); return AbiLibraryFunctions.ps(idS(s), mutS(s)); }
    function ptrBytes() external returns (uint256) {
        bytes memory x = hex"01";
        function(bytes memory, uint256) external pure returns (uint256) fp = d.hb;
        return fp(x, mutB(x));
    }
    function ptrBytesCall() external returns (uint256) {
        bytes memory x = hex"01";
        function(bytes memory, uint256) external pure returns (uint256) fp = d.hb;
        return fp(idB(x), mutB(x));
    }
    function stringArg() external returns (uint256) { bytes memory x = hex"31"; return d.hs(string(x), mutB(x)); }
}
