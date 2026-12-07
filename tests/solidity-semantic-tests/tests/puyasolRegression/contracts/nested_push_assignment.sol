// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

contract NestedPushAssignment {
    struct S { uint256[] inner; }
    uint256[][] aa;
    bytes[] bs;
    S[] ss;
    function t() external returns (uint256, uint256, uint256) {
        aa.push().push() = 5;
        aa.push().push() = 6;
        return (aa.length, aa[0][0], aa[1][0]);
    }
    function plain() external returns (uint256, uint256, uint256) {
        aa.push().push();
        aa[aa.length - 1].push() = 9;
        return (aa.length, aa[aa.length - 1].length, aa[aa.length - 1][1]);
    }
    function nestedBytes() external returns (uint256, bytes1, bytes1) {
        bs.push().push() = 0x0a;
        bs[0].push(0x0b);
        return (bs[0].length, bs[0][0], bs[0][1]);
    }
    function structMember() external returns (uint256, uint256) {
        ss.push().inner.push() = 7;
        return (ss.length, ss[0].inner[0]);
    }
}
