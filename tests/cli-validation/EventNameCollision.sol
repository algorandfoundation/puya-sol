// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// Overloads whose fields share ARC-4 types log one ARC-28 selector; EVM keeps
// them apart (topic0 is the keccak of each exact signature).
contract EventNameCollision {
    event E(uint256 v);
    event E(int256 v);
    event $E(uint256 v);
    event _E(uint256 v);

    function f() external {
        emit E(uint256(1));
        emit E(int256(-1));
        emit $E(2);
        emit _E(3);
    }
}
