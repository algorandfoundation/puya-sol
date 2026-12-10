// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

import {IntMath} from "libs/AVM.sol";

contract C {
    function sqrt(uint256 x) public pure returns (uint256) {
        return IntMath.sqrt(x);
    }

    function sqrt64(uint64 x) public pure returns (uint64) {
        return IntMath.sqrt64(x);
    }

    /// A narrower argument widens to the uint256 parameter.
    function sqrt128(uint128 x) public pure returns (uint256) {
        return IntMath.sqrt(x);
    }
}
