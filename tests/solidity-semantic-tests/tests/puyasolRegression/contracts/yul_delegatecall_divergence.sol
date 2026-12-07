// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

/// Yul delegatecall follows --allow-divergence delegatecall like Solidity's: refused without it, a failure when reached.
contract YulDelegate {
    function plain() external pure returns (uint256) {
        return 7;
    }

    function viaYul(address target) external returns (uint256 ok) {
        assembly {
            ok := delegatecall(0, target, 0, 0, 0, 0)
        }
    }
}
