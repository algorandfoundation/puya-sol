// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// `block.coinbase` and the assembly builtin `coinbase()` read one value. Both functions answer it as a word.
contract CoinbaseBoth {
    function member() external view returns (uint256 word) {
        address recipient = block.coinbase;
        assembly { word := recipient }
    }

    function builtin() external view returns (uint256 word) {
        assembly { word := coinbase() }
    }
}
