// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// An enum `E` declared in each of two files, with two and three members.
import {E as TwoMembers} from "./evm_route_tails/a.sol";
import {E as ThreeMembers} from "./evm_route_tails/b.sol";

contract SameNamedEnums {
    function twoMembers() external pure returns (TwoMembers) { return TwoMembers.B; }
    function threeMembers() external pure returns (ThreeMembers) { return ThreeMembers.C; }
}
