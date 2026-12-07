// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

// puyasolRegression — NOT an o.g. semantic test.
// `f(a, a)`: a write through the first parameter must be observed through the
// second inside the callee. Kept apart from memory_identity.sol because the
// value model cannot compile a mutable value passed twice.
contract MemoryIdentityRepeated {
    function writeThenReadOther(uint256[] memory p, uint256[] memory q) internal pure returns (uint256) {
        p[0] = 11;
        return q[0];
    }

    // f(a, a): a write through the first parameter is observed through the second
    function repeatedArgument() external pure returns (uint256) {
        uint256[] memory a = new uint256[](2);
        return writeThenReadOther(a, a);
    }
}
