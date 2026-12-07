// SPDX-License-Identifier: MIT
pragma solidity ^0.8.24;

// Writes through fixed-array / bytes / string storage parameters of CONTRACT
// functions.
contract StorageParamWrites {
    uint256[3] fa;
    bytes bs;
    string st;

    function setFa(uint256[3] storage a, uint256 v) internal { a[1] = v; }
    function pushBs(bytes storage b) internal { b.push(0x41); }
    function appendSt(string storage s) internal { bytes(s).push("x"); }

    function t1() external returns (uint256) { setFa(fa, 7); return fa[1]; }
    function t2() external returns (uint256) { pushBs(bs); return bs.length; }
    function t3() external returns (uint256) { appendSt(st); return bytes(st).length; }
}
