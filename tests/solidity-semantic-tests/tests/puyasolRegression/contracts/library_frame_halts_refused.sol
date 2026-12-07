// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// Halts that would have to end a public library call's frame from outside the library function's own body. Every
// line ending in `// halts` is reported.
library RefusedHalts {
    // An internal function of the library call.
    function haltInternal() internal pure {
        assembly { stop() } // halts
    }

    function callsInternalThatStops() public pure returns (uint256) {
        haltInternal();
        return 1;
    }

    // A public library function that also runs by an internal call, in its caller's frame.
    function stopsAndIsCalledInternally() public pure {
        assembly { stop() } // halts
    }

    function callsPublicThatStops() public pure returns (uint256) {
        stopsAndIsCalledInternally();
        return 2;
    }

    // A function with a modifier, and a modifier's own assembly.
    modifier passes() {
        _;
    }

    function stopsUnderModifier() public pure passes {
        assembly { stop() } // halts
    }

    modifier halting(bool early) {
        assembly { if early { stop() } } // halts
        _;
    }

    function underHaltingModifier(bool early) public pure halting(early) {}

    // A public library function reached both by a DELEGATECALL (its own frame ends) and by a call by name (its
    // caller's frame ends): one subroutine serves both.
    function returnsBothWays() public pure returns (uint256) {
        assembly { mstore(0, 7) return(0, 32) } // halts
    }

    function returnsByName() internal pure returns (uint256) {
        return returnsBothWays() + 100;
    }
}

contract RefusedLibraryFrameHalts {
    function viaInternal() external pure returns (uint256) {
        return RefusedHalts.callsInternalThatStops();
    }

    function viaPublic() external pure returns (uint256) {
        return RefusedHalts.callsPublicThatStops();
    }

    // Also a DELEGATECALL of the function callsPublicThatStops calls by name: both reach one subroutine.
    function viaPublicDirectly() external pure {
        RefusedHalts.stopsAndIsCalledInternally();
    }

    function viaModifier() external pure {
        RefusedHalts.stopsUnderModifier();
    }

    function viaHaltingModifier(bool early) external pure {
        RefusedHalts.underHaltingModifier(early);
    }

    function bothWaysCalled() external pure returns (uint256) {
        return RefusedHalts.returnsBothWays() + 1;
    }

    function bothWaysByName() external pure returns (uint256) {
        return RefusedHalts.returnsByName() + 1;
    }
}
