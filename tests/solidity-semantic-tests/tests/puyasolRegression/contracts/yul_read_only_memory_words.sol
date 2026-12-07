// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

uint256 constant C = 0x1f1e1d1c1b1a191817161514131211100f0e0d0c0b0a09080706050403020100;

function filled(uint256 n) pure returns (uint256[] memory a) {
    a = new uint256[](n);
    unchecked { for (uint256 i; i < n; ++i) a[i] = (i + 1) * C; }
}

// Assembly that only reads memory, through ranges: typed fields stay on the aligned word path, while a hashed
// range that straddles a 4096-byte memory page reads through the cross-page path.
contract YulReadOnlyMemoryRanges {
    function hashAround(uint256 n, uint256 offset) external pure returns (bytes32 h, uint256 typed) {
        uint256[] memory a = filled(n);
        assembly { h := keccak256(add(add(a, 32), offset), 64) }
        typed = a[offset / 32];
    }
}

// Yul words at any offset, including ones that straddle the page, keep the one cross-page helper.
contract YulReadOnlyMemoryWords {
    function wordAt(uint256 n, uint256 offset) external pure returns (bytes32 w, uint256 typed) {
        uint256[] memory a = filled(n);
        assembly { w := mload(add(add(a, 32), offset)) }
        typed = a[offset / 32];
    }
}
