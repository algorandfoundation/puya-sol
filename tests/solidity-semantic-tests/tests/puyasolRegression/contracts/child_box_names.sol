// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// Children whose names give no usable box name as they are: 27 bytes ("__cp_" ++ the name is a storage-slot key
// length) and more than 59 bytes (longer than a box name).
contract ChildWithATwentySevenLetter {
    uint256 public x;
    constructor(uint256 a) { x = a; }
}

contract ChildWhoseNameIsLongerThanTheSixtyFourBytesOfABoxNameByFarIndeed {
    uint256 public x;
    constructor(uint256 a) { x = a * 2; }
}

contract Maker {
    function short(uint256 a) external returns (uint256) { return new ChildWithATwentySevenLetter(a).x(); }
    function long(uint256 a) external returns (uint256) {
        return new ChildWhoseNameIsLongerThanTheSixtyFourBytesOfABoxNameByFarIndeed(a).x();
    }
}
