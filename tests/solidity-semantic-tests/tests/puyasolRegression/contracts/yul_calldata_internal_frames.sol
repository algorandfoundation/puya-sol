// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

/// Assembly in an internal or public function reads the CALL's calldata, whatever that function's own parameters
/// are: a constant offset inside the function's parameter words can lie past the end of a shorter call's data
/// (zero), and a parameter with no ABI form (a struct holding an internal function pointer) is no part of it.
contract CalldataInternalFrames {
    struct Op { function(uint256) internal pure returns (uint256) f; uint256 k; }

    function dbl(uint256 x) internal pure returns (uint256) { return x * 2; }

    function wide(uint256 a, uint256 b, uint256 c) internal pure returns (uint256 r) {
        assembly { r := calldataload(36) }
        r = r * 1000 + a + b + c;
    }
    function wideSize(uint256 a, uint256 b, uint256 c) internal pure returns (uint256 r) {
        assembly { r := add(calldatasize(), mul(1000, calldataload(4))) }
        r = r + a + b + c;
    }
    function pub(uint256 a, uint256 b, uint256 c) public pure returns (uint256 r) {
        assembly { r := calldataload(68) }
        r = r * 1000 + a + b + c;
    }
    function ext(uint256 a, uint256 b, uint256 c) external pure returns (uint256 r) {
        assembly { r := calldataload(68) }
        r = r * 1000 + a + b + c;
    }
    function useOp(Op memory op, uint256 x) internal pure returns (uint256 r) {
        assembly { r := calldataload(36) }
        r = op.f(r) + op.k + x;
    }

    function run(uint256 x) external pure returns (uint256) { return wide(x, 1, 2); }
    function runNone() external pure returns (uint256) { return wide(5, 1, 2); }
    function runTwo(uint256 x, uint256 y) external pure returns (uint256) { return wide(x, y, 2); }
    function runSize(uint256 x) external pure returns (uint256) { return wideSize(x, 1, 2); }
    function runPub(uint256 x) external pure returns (uint256) { return pub(x, 1, 2); }
    function runExt(uint256 x) external view returns (uint256) { return this.ext(x, 1, 2); }
    function runOp(uint256 a, uint256 b) external pure returns (uint256) { return useOp(Op(dbl, 5), a + b); }
}
