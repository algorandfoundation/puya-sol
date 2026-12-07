// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

abstract contract Base {
    function cb() public view returns (address) {
        return tx.origin;
    }
}

contract A is Base {}

contract B is Base {}
