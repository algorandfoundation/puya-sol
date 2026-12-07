// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;
pragma abicoder v1;

// Solar CODEGEN-011: under `pragma abicoder v1` solc cleans dirty arguments (a bool of 2, a uint8 or address
// with high bits) instead of reverting as v2 does.
contract AbiCoderV1 {
    function flag(bool b) external pure returns (uint256) { return b ? 1 : 0; }
    function narrow(uint8 x) external pure returns (uint256) { return x; }
    function account(address a) external pure returns (uint256) { return uint256(uint160(a)); }
    function signed(int8 x) external pure returns (int256) { return x; }
}
