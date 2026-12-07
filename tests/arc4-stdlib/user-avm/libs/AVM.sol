// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

/// A libs/AVM.sol supplied by the user: one of its functions calls an intrinsic by its bare name.
library Bits {
    function bitLength(uint256 x) internal pure returns (uint64) {
        x;
        require(false, "Bits.bitLength: requires puya-sol");
    }

    function twice(uint256 x) internal pure returns (uint256) { return bitLength(x) * 2; }
}
