// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// A storage copy between fixed arrays of 2**64 structs: solc loops over every element, which no gas limit
// completes, so the call reverts. A copy of four structs and a far element beside it work.
contract HugeStructArrayCopy {
    struct S { uint128 a; uint128 b; uint256 c; }
    S[2**64] big;
    S[2**64] other;
    S[4] small;
    S[4] smallOther;

    function copyBig() external { big = other; }
    function copySmall() external returns (uint256) { smallOther[3].c = 7; small = smallOther; return small[3].c; }
    function element() external returns (uint256) { other[2**63].c = 5; return other[2**63].c; }
}
