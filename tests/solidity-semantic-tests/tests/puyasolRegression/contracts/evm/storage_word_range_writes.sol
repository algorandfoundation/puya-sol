// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// Pseudo-random zero and nonzero sstore over a range of consecutive slots, then a digest of the range.
contract StorageWordRangeWrites {
    // pseudo-random sstore of zero / nonzero words over [base, base+span) (wrapping), one word per loop iteration
    function run(uint256 base, uint256 seed, uint256 steps, uint256 span) external returns (uint256 last) {
        uint256 x = seed;
        for (uint256 i = 0; i < steps; i++) {
            x = uint256(keccak256(abi.encode(x)));
            uint256 off = x % span;
            uint256 val = ((x >> 64) % 3 == 0) ? 0 : (x >> 128);
            assembly { sstore(add(base, off), val) }
            last = off;
        }
    }
    function digest(uint256 base, uint256 from, uint256 to) external view returns (bytes32 d) {
        for (uint256 i = from; i < to; i++) {
            uint256 v;
            assembly { v := sload(add(base, i)) }
            d = keccak256(abi.encode(d, v));
        }
    }
}
