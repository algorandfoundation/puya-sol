// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// Parameters that carry the names of the locals of a word-by-word storage array copy keep their values across the
// copy.
contract ParametersNamedLikeCopyLocals {
    uint256[200] a;
    uint256[200] b;
    function setB(uint256 i, uint256 v) external { b[i] = v; }
    function getA(uint256 i) external view returns (uint256) { return a[i]; }
    // A fixed storage array too large for one AVM value is copied by the inline word-copy path.
    function copy(uint64 cpcount, uint64 cpwords) external returns (uint64, uint64) {
        a = b;
        return (cpcount, cpwords);
    }
}
