// SPDX-License-Identifier: MIT
pragma solidity ^0.8.26;

/// A call that solc ABI-encodes fixes each argument's reference where the argument is evaluated and reads its
/// content when it encodes, after every argument ran. The shapes of memory argument beside an argument that runs
/// code: an index read from state, a member, a member of a call's result, nested calls, a choice between two, an
/// alias through a tuple or a local, storage, bytes, a struct with a dynamic member; and the calls that encode:
/// external, self, abi.encodeCall, abi.encode, `new`, an event, a public library function.
contract AbiShapesTarget {
    struct S { uint256 a; uint256[] list; }
    function h(uint256[] memory a, uint256 b) external pure returns (uint256) { return a[0] * 100 + b; }
    function hs(S memory s, uint256 b) external pure returns (uint256) { return s.a * 100 + s.list[0] * 10 + b; }
    function hb(bytes memory x, uint256 b) external pure returns (uint256) { return uint256(uint8(x[0])) * 100 + b; }
    function h2(uint256[] memory a, uint256[] memory c) external pure returns (uint256) { return a[0] * 100 + c[0]; }
}

library AbiShapesLibrary {
    function ph(uint256[] memory a, uint256 b) public pure returns (uint256) { return a[0] * 100 + b; }
}

contract AbiShapesChild {
    uint256 public got;
    constructor(uint256[] memory a, uint256 b) { got = a[0] * 100 + b; }
}

contract AbiArgumentShapes {
    AbiShapesTarget d;
    uint256 idx;
    uint256 trace;
    uint256[] sArr;
    struct W { uint256[] arr; uint256 n; }
    event Ev(uint256[] a, uint256 b);

    function mk() external { d = new AbiShapesTarget(); sArr.push(1); }
    function one() internal pure returns (uint256[] memory a) { a = new uint256[](1); a[0] = 1; }
    function val(uint256 v) internal pure returns (uint256[] memory a) { a = new uint256[](1); a[0] = v; }
    function idArr(uint256[] memory a) internal pure returns (uint256[] memory) { return a; }
    function mut(uint256[] memory a) internal pure returns (uint256) { a[0] = 7; return 5; }
    function bump() internal returns (uint256) { idx = 1; return 5; }
    function wrap(uint256[] memory a) internal pure returns (W memory w) { w.arr = a; w.n = 3; }
    function pick(uint256[] memory a, uint256[] memory b, bool first) internal pure returns (uint256[] memory) { return first ? a : b; }
    function two(uint256[] memory a) internal pure returns (uint256[] memory, uint256) { return (a, 2); }
    function note(uint256 v, uint256[] memory a) internal returns (uint256[] memory) { trace = trace * 10 + v; return a; }
    function noteV(uint256 v) internal returns (uint256) { trace = trace * 10 + v; return v; }
    function mutStorage() internal returns (uint256) { sArr[0] = 7; return 5; }
    function mutB(bytes memory x) internal pure returns (uint256) { x[0] = 0x07; return 5; }
    function idB(bytes memory x) internal pure returns (bytes memory) { return x; }
    function mutS(AbiShapesTarget.S memory s) internal pure returns (uint256) { s.a = 7; s.list[0] = 8; return 5; }
    function idS(AbiShapesTarget.S memory s) internal pure returns (AbiShapesTarget.S memory) { return s; }
    function mkS() internal pure returns (AbiShapesTarget.S memory s) { s.a = 1; s.list = new uint256[](1); s.list[0] = 2; }

    // An index read from state that a later argument changes: the element is chosen where the argument is evaluated.
    function indexState() external returns (uint256) { uint256[][] memory m = new uint256[][](2); m[0] = val(1); m[1] = val(2); idx = 0; return d.h(m[idx], bump()); }
    // The same with the later argument writing the chosen element.
    function indexWrite() external returns (uint256) { uint256[][] memory m = new uint256[][](2); m[0] = val(1); m[1] = val(2); return d.h(m[0], mut(m[0])); }
    function member() external returns (uint256) { W memory w = wrap(one()); return d.h(w.arr, mut(w.arr)); }
    function memberOfCall() external returns (uint256) { uint256[] memory a = one(); return d.h(wrap(a).arr, mut(a)); }
    function nestedCalls() external returns (uint256) { uint256[] memory a = one(); return d.h(idArr(idArr(a)), mut(a)); }
    function picked(bool first) external returns (uint256) { uint256[] memory a = one(); uint256[] memory b = val(2); return d.h(pick(a, b, first), mut(a)); }
    function tupleAlias() external returns (uint256) { uint256[] memory a = one(); (uint256[] memory x, ) = two(a); return d.h(x, mut(a)); }
    function localAlias() external returns (uint256) { uint256[] memory a = one(); uint256[] memory x = a; return d.h(x, mut(a)); }
    function bothRefs() external returns (uint256) { uint256[] memory a = one(); return d.h2(idArr(a), idArr2(a)); }
    function idArr2(uint256[] memory a) internal pure returns (uint256[] memory) { a[0] = 7; return a; }
    function order() external returns (uint256) { uint256[] memory a = one(); trace = 0; d.h(note(1, a), noteV(2)); return trace; }
    function orderMember() external returns (uint256) { uint256[] memory a = one(); trace = 0; d.h(wrapNote(a).arr, noteV(2)); return trace; }
    function wrapNote(uint256[] memory a) internal returns (W memory w) { trace = trace * 10 + 1; w.arr = a; }
    function storageArg() external returns (uint256) { sArr[0] = 1; return d.h(sArr, mutStorage()); }
    function bytesCall() external returns (uint256) { bytes memory x = hex"01"; return d.hb(idB(x), mutB(x)); }
    function bytesDirect() external returns (uint256) { bytes memory x = hex"01"; return d.hb(x, mutB(x)); }
    function structNested() external returns (uint256) { AbiShapesTarget.S memory s = mkS(); return d.hs(idS(s), mutS(s)); }
    function structDirect() external returns (uint256) { AbiShapesTarget.S memory s = mkS(); return d.hs(s, mutS(s)); }
    function selfCall() external returns (uint256) { uint256[] memory a = one(); return this.h0(idArr(a), mut(a)); }
    function h0(uint256[] memory a, uint256 b) external pure returns (uint256) { return a[0] * 100 + b; }
    function encodeCall_() external returns (uint256) { uint256[] memory a = one(); (bool ok, bytes memory r) = address(d).call(abi.encodeCall(AbiShapesTarget.h, (idArr(a), mut(a)))); require(ok); return abi.decode(r, (uint256)); }
    function encode() external pure returns (uint256) { uint256[] memory a = one(); (uint256[] memory x, uint256 y) = abi.decode(abi.encode(idArr(a), mut(a)), (uint256[], uint256)); return x[0] * 100 + y; }
    function created() external returns (uint256) { uint256[] memory a = one(); return new AbiShapesChild(idArr(a), mut(a)).got(); }
    function event_() external returns (uint256) { uint256[][] memory m = new uint256[][](2); m[0] = val(1); m[1] = val(2); idx = 0; emit Ev(m[idx], bump()); return idx; }
    function libraryCall() external pure returns (uint256) { uint256[] memory a = one(); return AbiShapesLibrary.ph(idArr(a), mut(a)); }
    function libraryDirect() external pure returns (uint256) { uint256[] memory a = one(); return AbiShapesLibrary.ph(a, mut(a)); }
}
