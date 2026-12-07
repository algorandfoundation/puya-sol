// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// `$` is a Solidity identifier character (solc liblangutil/Common.h):
// contract, library, child and event names may carry it.
library $Math {
    function $twice(uint256 v) public pure returns (uint256) {
        return v * 2;
    }
}

contract $Child {
    uint256 public $value;

    constructor(uint256 v) {
        $value = v;
    }
}

contract $Vault {
    event $Moved(uint256 amount);
    event $Ping();

    function make(uint256 v) external returns (address) {
        emit $Moved(v);
        emit $Ping();
        return address(new $Child($Math.$twice(v)));
    }

    function movedSelector() external pure returns (bytes32) {
        return $Moved.selector;
    }
}
