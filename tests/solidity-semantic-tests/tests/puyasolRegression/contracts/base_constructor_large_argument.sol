// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// A base constructor's memory argument too large for one AVM value (6,400 bytes) is shared with the base
// constructor by its offset, as any memory argument of an internal call.
abstract contract LargeBaseArgument {
    uint256 public first;
    uint256 public last;

    constructor(uint256[200] memory a) {
        first = a[3];
        last = a[199];
    }
}

function makeLargeArgument() pure returns (uint256[200] memory r) {
    r[3] = 11;
    r[199] = 13;
}

contract LargeBaseArgumentByConstructor is LargeBaseArgument {
    constructor() LargeBaseArgument(make()) {}

    function make() internal pure returns (uint256[200] memory r) {
        r[3] = 7;
        r[199] = 9;
    }
}

contract LargeBaseArgumentByList is LargeBaseArgument(makeLargeArgument()) {}
