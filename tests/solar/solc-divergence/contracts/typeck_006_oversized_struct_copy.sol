// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

// Solar TYPECK-006, a struct member: solc compiles the copy of a struct holding a uint256[2**64] and it panics
// with 0x41 when run.
contract OversizedStructCopy {
    struct S { uint256[2**64] values; }
    S internal s1;
    S internal s2;

    function copyStruct() external { s1 = s2; }
}
