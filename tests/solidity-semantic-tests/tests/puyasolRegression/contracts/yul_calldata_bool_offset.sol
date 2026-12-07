// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

/// A comparison (a Yul bool) used as the offset of `calldataload` and `calldatacopy`.
contract YulCalldataBoolOffset {
    function loadLt(uint256 a, uint256 b) external pure returns (uint256 r) {
        assembly { r := calldataload(lt(a, b)) }
    }

    function loadIszero(uint256 a) external pure returns (uint256 r) {
        assembly { r := calldataload(iszero(a)) }
    }

    function loadEqInSum(uint256 a, uint256 b) external pure returns (uint256 r) {
        assembly { r := add(calldataload(eq(a, b)), calldataload(gt(a, b))) }
    }

    function copyLt(uint256 a, uint256 b) external pure returns (bytes32 r) {
        assembly {
            calldatacopy(0, lt(a, b), 0x20)
            r := mload(0)
        }
    }

    function copySgt(int256 a, int256 b) external pure returns (bytes32 r) {
        assembly {
            calldatacopy(0, sgt(a, b), 0x20)
            r := mload(0)
        }
    }
}
