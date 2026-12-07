// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

contract NativeAddressCtor {
    struct S { address who; uint256 n; }
    mapping(address => uint256) public credit;

    constructor(address top, address[] memory many, S memory s) {
        credit[top] += 1;
        credit[many[0]] += 2;
        credit[s.who] += s.n;
    }
}
