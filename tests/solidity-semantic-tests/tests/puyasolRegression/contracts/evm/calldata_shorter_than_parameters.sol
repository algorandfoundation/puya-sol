// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// Calldata that ends before the parameters do, or carries a dirty word, for parameters the function reads and for
// parameters it never reads: solc decodes every parameter at entry, so each such call reverts.
contract CalldataShorterThanParameters {
    struct P { uint256 a; uint256 b; }
    function unnamed(uint256) external pure returns (uint256) { return 1; }
    function unused(uint256 a) external pure returns (uint256) { return 2; }
    function used(uint256 a) external pure returns (uint256) { return a; }
    function secondUnused(uint256 a, uint256 b) external pure returns (uint256) { return a; }
    function firstUnused(uint256 a, uint256 b) external pure returns (uint256) { return b; }
    function unusedBool(bool b) external pure returns (uint256) { return 3; }
    function unusedNarrow(uint8 a) external pure returns (uint256) { return 4; }
    function unusedAddress(address a) external pure returns (uint256) { return 5; }
    function unusedBytes(bytes calldata b) external pure returns (uint256) { return 6; }
    function unusedBytesMemory(bytes memory b) external pure returns (uint256) { return 7; }
    function unusedStruct(P calldata p) external pure returns (uint256) { return 8; }
    function unusedFixed(uint256[2] calldata xs) external pure returns (uint256) { return 9; }
    function unusedPublic(uint256 a) public pure returns (uint256) { return 10; }
    function noParameters() external pure returns (uint256) { return 11; }
}
