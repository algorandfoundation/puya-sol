// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// A public library function runs in its own EVM frame (a DELEGATECALL): stop in its assembly ends that frame and
// the caller goes on. With results declared, the caller decodes the returned bytes, none after a stop, and reverts.
// A Yul return reads the memory it returns, which assembly in a library call run in place may not
// (library_frame_memory_refused.sol).
library FrameHalts {
    function stopped(uint256[] storage s) public {
        s.push(1);
        assembly { stop() }
    }

    function stoppedEarly(uint256[] storage s, bool early) public {
        s.push(3);
        assembly { if early { stop() } }
        s.push(4);
    }

    function stoppedInYulFunction(uint256[] storage s) public {
        s.push(5);
        assembly {
            function halt() { stop() }
            halt()
        }
        s.push(6);
    }

    function stoppedWithResult() public pure returns (uint256) {
        assembly { stop() }
    }

    // Reached only through a call by name inside the library, no DELEGATECALL: it runs in its caller's frame, and
    // return ends the whole call with these bytes.
    function returnedByName() public pure returns (uint256) {
        assembly { mstore(0, 7) return(0, 32) }
    }

    function reachesReturnByName() internal pure returns (uint256) {
        return returnedByName() + 100;
    }

    // The library calls it by name from a function this program never runs: here only a DELEGATECALL reaches it.
    function stoppedAndCalledElsewhere(uint256[] storage s) public {
        s.push(7);
        assembly { stop() }
    }

    function callsByNameUnused(uint256[] storage s) public {
        stoppedAndCalledElsewhere(s);
        s.push(8);
    }
}

contract LibraryFrameHalts {
    uint256[] internal stored;

    // 100 * pushes + the last value pushed
    function summary() internal view returns (uint256) {
        return 100 * stored.length + (stored.length == 0 ? 0 : stored[stored.length - 1]);
    }

    function afterStop() external returns (uint256) {
        delete stored;
        FrameHalts.stopped(stored);
        return summary();
    }

    function afterEarlyStop(bool early) external returns (uint256) {
        delete stored;
        FrameHalts.stoppedEarly(stored, early);
        return summary();
    }

    function afterYulFunctionStop() external returns (uint256) {
        delete stored;
        FrameHalts.stoppedInYulFunction(stored);
        return summary();
    }

    function stopWithResult() external pure returns (uint256) {
        return FrameHalts.stoppedWithResult() + 1;
    }

    function returnByName() external pure returns (uint256) {
        return FrameHalts.reachesReturnByName() + 1;
    }

    function stopCalledElsewhere() external returns (uint256) {
        delete stored;
        FrameHalts.stoppedAndCalledElsewhere(stored);
        return summary();
    }
}
