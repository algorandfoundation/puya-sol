// SPDX-License-Identifier: MIT
pragma solidity ^0.8.24;

// Yul halts that do not run in the creation frame keep compiling.
contract RuntimeOnly {
    uint256 public x;
    constructor() { x = 5; }
    function f() external pure returns (uint256) { assembly { mstore(0, 9) return(0, 32) } }
}

// A terminating Yul function that is never called does not end creation.
contract UnusedYulFunction {
    uint256 public x;
    constructor() { assembly { function never() { stop() } } x = 6; }
}

// A public library call runs in its own EVM frame: its stop ends that frame only.
library HaltingLib {
    function halt() public pure { assembly { stop() } }
}

contract ViaPublicLibrary {
    uint256 public x;
    constructor() { HaltingLib.halt(); x = 43; }
}
