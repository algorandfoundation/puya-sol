// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

// Solar TYPECK-006: solc compiles storage copies of fixed arrays with more than 2**64 - 1 elements, and they panic
// with 0x41 (out of memory) when run.
contract OversizedCopy {
    uint256[2**64] internal a;
    uint256[2**64] internal b;

    function copyArray() external { a = b; }
    function indexedWrite() external returns (uint256) {
        a[2**63] = 5;
        return a[2**63];
    }
}
