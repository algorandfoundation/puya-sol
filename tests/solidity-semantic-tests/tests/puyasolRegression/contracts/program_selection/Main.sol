// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

import {Child} from "./Child.sol";
import {Linked, NeverCalled} from "./Libraries.sol";
import {Standalone} from "./Standalone.sol";
import {Unused} from "./Unused.sol";

// A compile of this file builds Main and what Main needs from the files it imports: Child, which it creates, and
// Linked when the call to it is linked. Unused and NeverCalled hold code the AVM cannot run and are never reached;
// Standalone is built only when its file is given as a source too.
contract Main {
    uint256 public last;

    function child(uint256 value) external returns (uint256) { return new Child(value).value(); }
    function twice(uint256 x) external returns (uint256) { last = Linked.twice(x); return last; }
}
