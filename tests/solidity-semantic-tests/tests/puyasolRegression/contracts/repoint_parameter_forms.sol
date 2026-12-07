// SPDX-License-Identifier: MIT
pragma solidity ^0.8.26;

/// Every source form that re-points a parameter (delete, a tuple swap, a tuple from a call, an assignment used as
/// a value, a branch, a loop, a struct, a nested or fixed array, bytes, a Yul assignment, a returned alias, a
/// calldata slice), in free, library, bound, contract and public functions, and a modifier re-pointing its own
/// parameter: the caller's variable keeps its reference in each.
struct S { uint256 x; uint256[] list; }

function mk(uint256 n) pure returns (uint256[] memory r, uint256 m) { r = new uint256[](n); m = n * 100; }
function fDelete(uint256[] memory a) pure returns (uint256) { delete a; return a.length; }
function fSwap(uint256[] memory a, uint256[] memory b) pure returns (uint256) { (a, b) = (b, a); return a.length * 10 + b.length; }
function fTupleCall(uint256[] memory a) pure returns (uint256) { uint256 n; (a, n) = mk(4); return a.length + n; }
function fInExpr(uint256[] memory a, uint256[] memory b) pure returns (uint256) { return (a = b).length; }
function fCond(uint256[] memory a, bool c) pure returns (uint256) { if (c) a = new uint256[](6); return a.length; }
function fLoop(uint256[] memory a) pure returns (uint256) { for (uint256 i = 0; i < 2; i++) a = new uint256[](a.length + 1); return a.length; }
function fStruct(S memory v, S memory w) pure returns (uint256) { v = w; v.x = 77; return v.x; }
function fStructMember(S memory v) pure returns (uint256) { v.list = new uint256[](5); return v.list.length; }
function fNested(uint256[][] memory a) pure returns (uint256) { a = new uint256[][](3); return a.length; }
function fElement(uint256[][] memory a) pure returns (uint256) { a[0] = new uint256[](4); return a[0].length; }
function fFixed(uint256[2] memory a) pure returns (uint256) { a = [uint256(8), 9]; return a[0]; }
function fBytes(bytes memory b) pure returns (uint256) { b = "abcdef"; return b.length; }
function fString(string memory s) pure returns (uint256) { s = "xy"; return bytes(s).length; }
function fAsm(uint256[] memory a, uint256[] memory b) pure returns (uint256 n) { assembly { a := b } n = a.length; }
function fRet(uint256[] memory a) pure returns (uint256[] memory r) { r = a; a = new uint256[](9); r[0] = 5; }
function fCdSlice(uint256[] calldata a) pure returns (uint256) { a = a[1:]; return a.length; }
function fWriteRepointWrite(S memory v) pure returns (uint256) { v.x = 5; v = S(6, new uint256[](1)); v.x = 7; return v.x; }
function fDeleteStruct(S memory v) pure returns (uint256) { delete v; return v.x; }
function fCompound(uint256[] memory a, uint256[] memory b, bool c) pure returns (uint256) { a = c ? b : a; a[0] = 9; return a.length; }

library L {
    function lDelete(uint256[] memory a) internal pure returns (uint256) { delete a; return a.length; }
    function lSwap(uint256[] memory a, uint256[] memory b) internal pure returns (uint256) { (a, b) = (b, a); return a.length * 10 + b.length; }
    function lStruct(S memory v, S memory w) internal pure returns (uint256) { v = w; v.x = 77; return v.x; }
    function lBound(uint256[] memory a, uint256 n) internal pure returns (uint256) { a = new uint256[](n); return a.length; }
}

contract RepointParameterForms {
    using L for uint256[];
    function arr(uint256 n) internal pure returns (uint256[] memory a) { a = new uint256[](n); for (uint256 i = 0; i < n; i++) a[i] = i + 1; }
    function st(uint256 x) internal pure returns (S memory v) { v.x = x; v.list = new uint256[](2); }

    function vDelete() external pure returns (uint256) { uint256[] memory a = arr(3); uint256 r = fDelete(a); return r * 10 + a.length; }
    function vSwap() external pure returns (uint256) { uint256[] memory a = arr(3); uint256[] memory b = arr(5); uint256 r = fSwap(a, b); return r * 100 + a.length * 10 + b.length; }
    function vTupleCall() external pure returns (uint256) { uint256[] memory a = arr(3); uint256 r = fTupleCall(a); return r * 10 + a.length; }
    function vInExpr() external pure returns (uint256) { uint256[] memory a = arr(3); uint256[] memory b = arr(5); uint256 r = fInExpr(a, b); return r * 10 + a.length; }
    function vCond(bool c) external pure returns (uint256) { uint256[] memory a = arr(3); uint256 r = fCond(a, c); return r * 10 + a.length; }
    function vLoop() external pure returns (uint256) { uint256[] memory a = arr(3); uint256 r = fLoop(a); return r * 10 + a.length; }
    function vStruct() external pure returns (uint256) { S memory v = st(1); S memory w = st(2); uint256 r = fStruct(v, w); return r * 10000 + v.x * 100 + w.x; }
    function vStructMember() external pure returns (uint256) { S memory v = st(1); uint256 r = fStructMember(v); return r * 10 + v.list.length; }
    function vNested() external pure returns (uint256) { uint256[][] memory a = new uint256[][](2); uint256 r = fNested(a); return r * 10 + a.length; }
    function vElement() external pure returns (uint256) { uint256[][] memory a = new uint256[][](2); a[0] = arr(1); uint256 r = fElement(a); return r * 10 + a[0].length; }
    function vFixed() external pure returns (uint256) { uint256[2] memory a = [uint256(1), 2]; uint256 r = fFixed(a); return r * 10 + a[0]; }
    function vBytes() external pure returns (uint256) { bytes memory b = "abc"; uint256 r = fBytes(b); return r * 10 + b.length; }
    function vString() external pure returns (uint256) { string memory s = "abc"; uint256 r = fString(s); return r * 10 + bytes(s).length; }
    function vAsm() external pure returns (uint256) { uint256[] memory a = arr(3); uint256[] memory b = arr(5); uint256 r = fAsm(a, b); return r * 10 + a.length; }
    function vRet() external pure returns (uint256) { uint256[] memory a = arr(3); uint256[] memory r = fRet(a); return r.length * 100 + a.length * 10 + a[0]; }
    function vCdSlice(uint256[] calldata a) external pure returns (uint256) { uint256 r = fCdSlice(a); return r * 10 + a.length; }
    function vWriteRepointWrite() external pure returns (uint256) { S memory v = st(1); uint256 r = fWriteRepointWrite(v); return r * 10 + v.x; }
    function vDeleteStruct() external pure returns (uint256) { S memory v = st(4); uint256 r = fDeleteStruct(v); return r * 10 + v.x; }
    function vCompound(bool c) external pure returns (uint256) { uint256[] memory a = arr(3); uint256[] memory b = arr(5); uint256 r = fCompound(a, b, c); return r * 100 + a[0] * 10 + b[0]; }
    function vLDelete() external pure returns (uint256) { uint256[] memory a = arr(3); uint256 r = L.lDelete(a); return r * 10 + a.length; }
    function vLSwap() external pure returns (uint256) { uint256[] memory a = arr(3); uint256[] memory b = arr(5); uint256 r = L.lSwap(a, b); return r * 100 + a.length * 10 + b.length; }
    function vLStruct() external pure returns (uint256) { S memory v = st(1); S memory w = st(2); uint256 r = L.lStruct(v, w); return r * 10000 + v.x * 100 + w.x; }
    function vLBound() external pure returns (uint256) { uint256[] memory a = arr(3); uint256 r = a.lBound(8); return r * 10 + a.length; }

    // The same forms in contract functions (the builder that already had the local).
    function cDelete(uint256[] memory a) internal pure returns (uint256) { delete a; return a.length; }
    function cSwap(uint256[] memory a, uint256[] memory b) internal pure returns (uint256) { (a, b) = (b, a); return a.length * 10 + b.length; }
    function cTupleCall(uint256[] memory a) internal pure returns (uint256) { uint256 n; (a, n) = mk(4); return a.length + n; }
    function cInExpr(uint256[] memory a, uint256[] memory b) internal pure returns (uint256) { return (a = b).length; }
    function vCDelete() external pure returns (uint256) { uint256[] memory a = arr(3); uint256 r = cDelete(a); return r * 10 + a.length; }
    function vCSwap() external pure returns (uint256) { uint256[] memory a = arr(3); uint256[] memory b = arr(5); uint256 r = cSwap(a, b); return r * 100 + a.length * 10 + b.length; }
    function vCTupleCall() external pure returns (uint256) { uint256[] memory a = arr(3); uint256 r = cTupleCall(a); return r * 10 + a.length; }
    function vCInExpr() external pure returns (uint256) { uint256[] memory a = arr(3); uint256[] memory b = arr(5); uint256 r = cInExpr(a, b); return r * 10 + a.length; }
    // RepointParameterForms public function called from outside with the re-pointing forms on its own parameters.
    function pDelete(uint256[] memory a) public pure returns (uint256) { delete a; return a.length; }
    function pSwap(uint256[] memory a, uint256[] memory b) public pure returns (uint256) { (a, b) = (b, a); return a.length * 10 + b.length; }

    // RepointParameterForms modifier that re-points its own parameter: the function's argument is another variable.
    modifier rep(uint256[] memory m) { m = new uint256[](8); _; }
    modifier repS(S memory m) { m.x = 9; m = S(1, new uint256[](0)); m.x = 2; _; }
    modifier del(uint256[] memory m) { delete m; _; }
    function mOwn() external pure returns (uint256) { uint256[] memory p = arr(3); return mOwnI(p) * 10 + p.length; }
    function mOwnI(uint256[] memory p) internal pure rep(p) returns (uint256) { return p.length; }
    function mOwnS() external pure returns (uint256) { S memory p = st(4); return mOwnSI(p) * 10 + p.x; }
    function mOwnSI(S memory p) internal pure repS(p) returns (uint256) { return p.x; }
    function mDel() external pure returns (uint256) { uint256[] memory p = arr(3); return mDelI(p) * 10 + p.length; }
    function mDelI(uint256[] memory p) internal pure del(p) returns (uint256) { return p.length; }
}
