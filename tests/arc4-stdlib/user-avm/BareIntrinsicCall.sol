// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

import "libs/AVM.sol";

contract BareIntrinsicCall {
    function f(uint256 x) external pure returns (uint256) { return Bits.twice(x); }
}
