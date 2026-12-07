// SPDX-License-Identifier: MIT
pragma solidity ^0.8.24;

// Reads only: passing by value is exact, must keep compiling.
contract StorageParamReads {
    uint256[3] fa = [uint256(1), 2, 3];
    bytes bs = hex"0102";
    function sum(uint256[3] storage a) internal view returns (uint256) { return a[0] + a[1] + a[2]; }
    function len(bytes storage b) internal view returns (uint256) { return b.length; }
    function t() external view returns (uint256) { return sum(fa) * 10 + len(bs); }
}
