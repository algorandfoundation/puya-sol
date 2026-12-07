// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// tx.gasprice and block.gaslimit read in a function the contract calls on itself are those of the transaction:
// the same values the caller reads.
contract SelfCallGasPriceAndLimit {
    function gp() external view returns (uint256) { return tx.gasprice; }
    function gl() external view returns (uint256) { return block.gaslimit; }
    function sameGasPrice() external view returns (bool) { return this.gp() == tx.gasprice; }
    function sameGasLimit() external view returns (bool) { return this.gl() == block.gaslimit; }
}
