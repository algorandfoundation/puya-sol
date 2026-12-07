// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// A function invoking a VIRTUAL modifier runs the host's override: facts of the
// override's body (calldata reads, memory observation, raw return) apply to it.
contract RBase {
    uint public afterCount;
    modifier outerMod() { _; afterCount += 1; }
    modifier retV() virtual { _; }
    modifier retC() { assembly { mstore(0, 77) return(0, 32) } _; }
    function selfTargetV() public outerMod retV returns (uint) { return 7; }
    function selfTargetC() public outerMod retC returns (uint) { return 7; }
    function callSelfV() external returns (uint) { return this.selfTargetV(); }
    function callSelfC() external returns (uint) { return this.selfTargetC(); }

    // stable function-pointer locals: virtual / super / this.f resolution
    function vf() public virtual returns (uint) { return 1; }
    function vi() internal virtual returns (uint) { return 10; }
    function viaStablePtr() external returns (uint) { function() external returns (uint) fp = this.vf; return fp(); }
    function viaStableInternal() external returns (uint) { function() internal returns (uint) fp = vi; return fp(); }
}

contract RDerived is RBase {
    modifier retV() override { assembly { mstore(0, 99) return(0, 32) } _; }
    function vf() public override returns (uint) { return 2; }
    function vi() internal override returns (uint) { return 20; }
    function viaSuperPtr() external returns (uint) { function() internal returns (uint) fp = super.vi; return fp(); }
}
