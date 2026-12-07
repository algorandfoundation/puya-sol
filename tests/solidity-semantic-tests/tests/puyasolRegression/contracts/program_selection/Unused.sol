// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

contract Unused {
    function make() external returns (address made) { assembly { made := create(0, 0, 0) } }
}
