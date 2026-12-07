// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// A function invoking a VIRTUAL modifier runs the host's override: facts of the
// override's body (calldata reads, memory observation, raw return) apply to it.
contract VBase {
    // --- calldata frame ---
    uint public seenV;
    uint public seenC;
    modifier probeV() virtual { _; }
    modifier probeC() { uint v; assembly { v := calldataload(4) } seenC = v; _; }
    function innerV(uint x) internal probeV returns (uint) { return x + 1; }
    function innerC(uint x) internal probeC returns (uint) { return x + 1; }
    function entryV(uint a) external returns (uint) { return innerV(a + 100); }
    function entryC(uint a) external returns (uint) { return innerC(a + 100); }

    // --- elided unnamed memory return initializer vs FMP observer ---
    struct P { uint a; uint b; }
    uint public fmpV;
    uint public fmpC;
    modifier obsV() virtual { _; }
    modifier obsC() { uint m; assembly { m := mload(0x40) } fmpC = m; _; }
    function hV() internal obsV returns (P memory p) { p.a = 1; }
    function gV() internal returns (P memory) { return hV(); }
    function hC() internal obsC returns (P memory p) { p.a = 1; }
    function gC() internal returns (P memory) { return hC(); }
    function runV() external returns (uint) { P memory r = gV(); return r.a; }
    function runC() external returns (uint) { P memory r = gC(); return r.a; }
}

contract VDerived is VBase {
    modifier probeV() override { uint v; assembly { v := calldataload(4) } seenV = v; _; }
    modifier obsV() override { uint m; assembly { m := mload(0x40) } fmpV = m; _; }
}
