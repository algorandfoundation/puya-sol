// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

abstract contract GetterOverrideBase {
    function x() external view virtual returns (uint256) { return 111; }
    function x(uint256 a) external pure returns (uint256) { return a + 7; }
}

contract GetterOverride is GetterOverrideBase {
    uint256 public override x = 42;
}
