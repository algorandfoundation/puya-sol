// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

// Solar CODEGEN-013: solc evaluates a constant's initializer at every use, in the use's arithmetic mode, so a
// constant whose initializer overflows reverts where it is read checked and wraps inside `unchecked`.
contract ConstantsArithmeticMode {
    uint8 constant A = 255;
    uint8 constant C = A + 1;
    uint256 constant MAX = type(uint256).max;
    uint256 constant TWICE = MAX * 2;
    int8 constant MIN8 = type(int8).min;
    int8 constant NEG = -MIN8;

    function checkedRead() external pure returns (uint8) { return C; }
    function uncheckedRead() external pure returns (uint8) { unchecked { return C; } }
    function uncheckedWide() external pure returns (uint256) { unchecked { return TWICE; } }
    function checkedWide() external pure returns (uint256) { return TWICE; }
    function uncheckedNegate() external pure returns (int8) { unchecked { return NEG; } }
    function checkedNegate() external pure returns (int8) { return NEG; }
}
