// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// Narrow results that assembly left dirty in free, library and internal functions (uint8, int8, a uint16 beside a
// bool) are cleaned where solc cleans them.
function freeDirty() pure returns (uint8 r) { assembly { r := 0x1ff } }
function freeSigned() pure returns (int8 r) { assembly { r := 0x17f } }
library L {
    function libDirty() internal pure returns (uint8 r) { assembly { r := 0x1ff } }
    function libPair() internal pure returns (uint16 a, bool b) { assembly { a := 0x12345 b := 2 } }
}
contract DirtyNarrowReturns {
    function inDirty() internal pure returns (uint8 r) { assembly { r := 0x1ff } }
    function a() public pure returns (uint8) { return freeDirty(); }
    function b() public pure returns (uint8) { return L.libDirty(); }
    function c() public pure returns (uint8) { return inDirty(); }
    function d() public pure returns (uint256) { return uint256(freeDirty()) + 1; }
    function e() public pure returns (uint256) { return uint256(L.libDirty()) + 1; }
    function f() public pure returns (uint256) { return uint256(inDirty()) + 1; }
    function g() public pure returns (int256) { return int256(freeSigned()); }
    function h() public pure returns (uint256, bool) { (uint16 x, bool y) = L.libPair(); return (uint256(x), y); }
    function i() public pure returns (bool) { return freeDirty() == 255; }
}
