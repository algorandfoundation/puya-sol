// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// Shifts whose amounts are themselves shifts.
contract NestedShiftAmounts {
    // a uint64-carrier shift nested in the amount of a uint256 shift
    function nested(uint256 b, uint64 a, uint256 s) external pure returns (uint256) {
        return b << (a << s);
    }
    // the same two shifts as siblings
    function siblings(uint256 b, uint64 a, uint256 s) external pure returns (uint256) {
        uint64 x = a << s;
        uint256 y = b << s;
        return uint256(x) + y;
    }
    // uint256 shift nested in the amount of a uint64 shift
    function nested2(uint64 a, uint256 b, uint256 s) external pure returns (uint64) {
        return a >> (b >> s);
    }
}
