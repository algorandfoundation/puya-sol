// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// A condition selecting between differently stored places: a struct state
// variable and a struct element inside an array.
contract ConditionalStorageMixed {
    struct Q { uint256 f; uint256 g; }
    Q q1;
    Q[] qs;

    function write(bool c) external returns (uint256, uint256) {
        if (qs.length == 0) qs.push();
        (c ? q1 : qs[0]).f = 7;
        return (q1.f, qs[0].f);
    }
}
