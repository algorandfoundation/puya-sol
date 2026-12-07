// SPDX-License-Identifier: MIT
pragma solidity ^0.8.24;

// Every Yul return/stop below can run in the EVM creation frame, where it would
// deploy the returned memory (or no code) instead of the contract. Each `// halts`
// line must be reported as a compile error.

contract DirectReturn {
    uint256 public x;
    constructor() { x = 5; assembly { mstore(0, 7) return(0, 32) } } // halts
}

contract DirectStop {
    uint256 public x;
    constructor() { x = 5; assembly { stop() } } // halts
}

contract ViaYulFunction {
    constructor() { assembly { function done() { return(0, 0) } done() } } // halts
}

// Conservative: also used at runtime, still refused.
contract ViaHelper {
    constructor() { _halt(); }
    function run() external { _halt(); }
    function _halt() internal { assembly { return(0, 0) } } // halts
}

contract ViaModifier {
    modifier halts() { assembly { stop() } _; } // halts
    constructor() halts() {}
}

contract Base {
    constructor() { assembly { return(0, 0) } } // halts
}
contract ViaBase is Base {}

contract ViaInitializer {
    uint256 public x = init();
    function init() internal returns (uint256) { assembly { stop() } } // halts
}

contract ViaPointer {
    constructor() { function() internal fp = _halt; fp(); }
    function _halt() internal { assembly { stop() } } // halts
}
