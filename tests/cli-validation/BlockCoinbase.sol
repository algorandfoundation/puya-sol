// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

contract BlockCoinbase {
    function recipient() external view returns (address) {
        return block.coinbase;
    }
}
