// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// Two contracts named T in different files, both created: their artifacts, deploy template and child boxes go
// by their qualified names.
import {T} from "./child_name_collision/a/T.sol";
import {T as T2} from "./child_name_collision/b/T.sol";

contract Maker {
    function makeA(uint256 a) external returns (uint256) { return new T(a).x(); }
    function makeB() external returns (uint256) { return new T2().y(); }
}
