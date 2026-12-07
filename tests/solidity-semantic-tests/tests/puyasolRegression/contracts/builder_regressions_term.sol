// SPDX-License-Identifier: MIT
pragma solidity ^0.8.24;

// A terminating Yul helper in an internal function halts with a runtime
// return region (was rejected: "return with non-constant offset").
contract TermHalt {
    function term(uint256 x) internal pure returns (uint256) {
        assembly {
            function fin(v) { mstore(0, v) return(0, 0x20) }
            if gt(x, 10) { fin(x) }
        }
        return x + 1;
    }
    function viaTerm(uint256 x) external pure returns (uint256) { return term(x) * 2; }
}
