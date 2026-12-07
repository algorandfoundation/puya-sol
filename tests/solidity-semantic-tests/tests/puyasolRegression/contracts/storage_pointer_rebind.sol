// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

contract StoragePointerRebind {
    mapping(uint => uint) ma;
    mapping(uint => uint) mb;

    function mp1() external returns (uint, uint, uint) {
        mapping(uint => uint) storage r = ma;
        (r = mb)[1] = 5;
        r[2] = 6;
        return (ma[2], mb[1], mb[2]);
    }

    function mp2(bool c) external returns (uint, uint) {
        mapping(uint => uint) storage r = ma;
        if (c) r = mb;
        r[3] = 8;
        return (ma[3], mb[3]);
    }

    function tup() external returns (uint, uint, uint) {
        mapping(uint => uint) storage r = ma;
        mapping(uint => uint) storage q = mb;
        (r, q) = (q, r);
        r[4] = 1;
        q[5] = 2;
        return (mb[4], ma[5], ma[4]);
    }
}
