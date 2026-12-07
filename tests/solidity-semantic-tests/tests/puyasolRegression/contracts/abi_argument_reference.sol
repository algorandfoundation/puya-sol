// SPDX-License-Identifier: MIT
pragma solidity ^0.8.22;

/// solc ABI-encodes a call's arguments after every argument has run, from the memory each reference points to.
/// A memory argument that is not a variable (a call's result, a conditional, an assignment) was copied when it
/// was evaluated, so a later argument writing through the same reference (`mut(a)`) was not seen.
contract AbiArgumentTarget {
    struct S { uint256 a; uint256 b; }
    function h(uint256[] memory a, uint256 b) external pure returns (uint256) { return a[0] * 100 + b; }
    function hs(S memory s, uint256 b) external pure returns (uint256) { return s.a * 100 + b; }
    function hf(uint256[2] memory a, uint256 b) external pure returns (uint256) { return a[0] * 100 + b; }
}

contract AbiArgumentReference {
    AbiArgumentTarget d;
    event Ev(uint256[] a, uint256 b);
    error Er(uint256[] a, uint256 b);
    function mk() external { d = new AbiArgumentTarget(); }
    function idArr(uint256[] memory a) internal pure returns (uint256[] memory) { return a; }
    function mut(uint256[] memory a) internal pure returns (uint256) { a[0] = 7; return 5; }
    function idS(AbiArgumentTarget.S memory s) internal pure returns (AbiArgumentTarget.S memory) { return s; }
    function mutS(AbiArgumentTarget.S memory s) internal pure returns (uint256) { s.a = 7; return 5; }
    function idF(uint256[2] memory a) internal pure returns (uint256[2] memory) { return a; }
    function mutF(uint256[2] memory a) internal pure returns (uint256) { a[0] = 7; return 5; }
    function hInt(uint256[] memory a, uint256 b) internal pure returns (uint256) { return a[0] * 100 + b; }
    function one() internal pure returns (uint256[] memory a) { a = new uint256[](1); a[0] = 1; }
    function fresh() internal pure returns (uint256[] memory a) { a = new uint256[](1); a[0] = 3; }

    function direct() external returns (uint256) { uint256[] memory a = one(); return d.h(a, mut(a)); }
    function viaCall() external returns (uint256) { uint256[] memory a = one(); return d.h(idArr(a), mut(a)); }
    function viaCond(bool c) external returns (uint256) { uint256[] memory a = one(); uint256[] memory b = one(); b[0] = 2; return d.h(c ? a : b, mut(a)); }
    function viaAssign() external returns (uint256) { uint256[] memory a = one(); uint256[] memory b; return d.h(b = a, mut(a)); }
    function viaStruct() external returns (uint256) { AbiArgumentTarget.S memory s = AbiArgumentTarget.S(1, 2); return d.hs(idS(s), mutS(s)); }
    function directStruct() external returns (uint256) { AbiArgumentTarget.S memory s = AbiArgumentTarget.S(1, 2); return d.hs(s, mutS(s)); }
    function viaFixed() external returns (uint256) { uint256[2] memory f; f[0] = 1; return d.hf(idF(f), mutF(f)); }
    // A fresh value nothing else refers to: the later argument cannot reach it.
    function viaFresh() external returns (uint256) { uint256[] memory a = one(); return d.h(fresh(), mut(a)); }
    function internalCtl() external pure returns (uint256) { uint256[] memory a = one(); return hInt(idArr(a), mut(a)); }
    function evCall() external { uint256[] memory a = one(); emit Ev(idArr(a), mut(a)); }
    function evCond(bool c) external { uint256[] memory a = one(); uint256[] memory b = one(); emit Ev(c ? a : b, mut(a)); }
    function evDirect() external { uint256[] memory a = one(); emit Ev(a, mut(a)); }
    function erCall() external pure { uint256[] memory a = one(); revert Er(idArr(a), mut(a)); }
    function erDirect() external pure { uint256[] memory a = one(); revert Er(a, mut(a)); }
}
