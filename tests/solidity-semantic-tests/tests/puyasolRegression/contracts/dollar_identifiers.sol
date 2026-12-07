// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// `$` is a Solidity identifier character (solc liblangutil/Common.h): contract,
// library, child, function, event and variable names may carry it, and an
// event keeps it in its ARC-28 name (puya's emit would cut `$Moved` to `Moved`).
library $Math {
    function $twice(uint256 v) public pure returns (uint256) {
        return v * 2;
    }

    function $inc(uint256 v) internal pure returns (uint256) {
        return v + 1;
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
    event Moved(uint256 amount);
    event $Ping();

    $Child private $last;

    function $make(uint256 v) external returns (uint256) {
        $last = new $Child($Math.$inc($Math.$twice(v)));
        emit $Moved(v);
        emit Moved(v + 1);
        emit $Ping();
        return $last.$value();
    }

    function selectors() external pure returns (bytes32, bytes32, bytes32) {
        return ($Moved.selector, Moved.selector, $Ping.selector);
    }
}
