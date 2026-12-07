// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// A struct `S` declared in each of two files, with members of different types.
import {S as Signed} from "./evm_route_tails/a.sol";
import {S as Unsigned} from "./evm_route_tails/b.sol";

contract SameNamedStructs {
    function signedStruct() external pure returns (Signed memory s) { s.a = -5; }
    function unsignedStruct() external pure returns (Unsigned memory s) { s.a = 200; }
}
