// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

contract NativeAddress {
    address public owner = msg.sender;
    mapping(address => uint256) public credit;

    function give(address who, uint256 amount) external { credit[who] += amount; }
    function isOwner(address who) external view returns (bool) { return who == owner; }
}
