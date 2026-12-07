// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

library Linked {
    function twice(uint256 x) public pure returns (uint256) { return 2 * x; }
}

library NeverCalled {
    function make() public returns (address made) { assembly { made := create(0, 0, 0) } }
}
