// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// Writes through a storage reference selected by a condition hit the selected
// storage, never a copy.
contract ConditionalStorageWrite {
    struct Q { uint256 f; uint256 g; }
    Q q1; Q q2;
    uint256[] a1; uint256[] a2;
    uint256[3] fa1; uint256[3] fa2;
    mapping(uint256 => Q) mq;
    mapping(uint256 => uint256) ma;
    mapping(uint256 => uint256) mb;

    function reset() internal {
        delete q1; delete q2; delete a1; delete a2; delete fa1; delete fa2;
        a1.push(1); a2.push(2);
    }
    function ct1(bool c) external returns (uint256, uint256) {
        reset();
        (c ? q1 : q2).f = 7;
        return (q1.f, q2.f);
    }
    function ct2(bool c) external returns (uint256, uint256) {
        reset();
        (c ? a1 : a2)[0] = 5;
        return (a1[0], a2[0]);
    }
    function ct3(bool c) external returns (uint256, uint256) {
        reset();
        (c ? a1 : a2).push(3);
        return (a1.length, a2.length);
    }
    function ct4(bool c) external returns (uint256, uint256) {
        reset();
        (c ? q1 : q2).f++;
        return (q1.f, q2.f);
    }
    function ct5(bool c) external returns (uint256, uint256) {
        reset();
        q1.f = 4; q2.f = 4;
        delete (c ? q1 : q2).f;
        return (q1.f, q2.f);
    }
    function ct6(bool c) external returns (uint256, uint256) {
        reset();
        (c ? fa1 : fa2)[1] = 9;
        return (fa1[1], fa2[1]);
    }
    function ct7(bool c) external returns (uint256, uint256) {
        reset();
        (c ? q1 : q2).f += 3;
        return (q1.f, q2.f);
    }
    function ct8(bool c) external returns (uint256, uint256) {
        delete mq[1]; delete mq[2];
        (c ? mq[1] : mq[2]).g = 4;
        return (mq[1].g, mq[2].g);
    }
}
