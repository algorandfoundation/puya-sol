// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

contract AssemblyPrecompileCall {
    function hash(uint256 x) external returns (bytes32 h) {
        assembly {
            mstore(0, x)
            if iszero(call(100000, 2, 0, 0, 32, 0, 32)) { revert(0, 0) }
            h := mload(0)
        }
    }
}
