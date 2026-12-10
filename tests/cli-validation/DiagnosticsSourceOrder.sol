// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

interface IOracle {
    function price() external view returns (uint256);
}

// The private helper defined last is lowered before the functions above it: its warning (line 25) and error
// (line 26) are found before those on lines 15, 16 and 20.
contract DiagnosticsSourceOrder {
    IOracle oracle;

    function first() external view returns (uint256) {
        return
            oracle.price() +
            block.chainid;
    }

    function second() external view returns (uint256) {
        return _helper() + oracle.price();
    }

    function _helper() private view returns (uint256) {
        return
            oracle.price() +
            block.chainid;
    }
}
