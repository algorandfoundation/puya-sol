// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// A constant's initializer is evaluated in the arithmetic mode of the place that uses it: it wraps inside unchecked
// and reverts outside.
uint256 constant FA = type(uint256).max;
uint256 constant FB = FA + 1;
contract ConstantsInUncheckedBlocks {
    uint256 constant A = type(uint256).max;
    uint256 constant B = A + 1;
    uint8 constant C8 = uint8(200) + uint8(100);
    int8 constant NEG = -int8(-128);
    uint256 constant D = uint256(1) / uint256(0 * 5 + 1 - 1 + 1) - 2;
    function chk() external pure returns (uint256) { return B; }
    function unchk() external pure returns (uint256) { unchecked { return B; } }
    function unchk8() external pure returns (uint8) { unchecked { return C8; } }
    function chk8() external pure returns (uint8) { return C8; }
    function unchkNeg() external pure returns (int8) { unchecked { return NEG; } }
    function unchkFile() external pure returns (uint256) { unchecked { return FB; } }
    function unchkD() external pure returns (uint256) { unchecked { return D; } }
    function unchkExpr() external pure returns (uint256) { unchecked { return B + 1; } }
    function chkUse() external pure returns (uint256 r) { unchecked { r = A; } r = r - B; }
}
