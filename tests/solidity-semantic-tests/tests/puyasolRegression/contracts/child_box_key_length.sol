// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

contract TwentySevenCharacterChildXy {
    uint256 public x = 1;
}

contract Parent {
    function make() external returns (address) {
        return address(new TwentySevenCharacterChildXy());
    }
}
