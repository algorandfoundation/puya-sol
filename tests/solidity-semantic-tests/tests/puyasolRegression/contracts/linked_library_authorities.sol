// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// Under --link-library a call to the library is a DELEGATECALL its caller sends as an inner transaction: the caller
// creates a delegate copy of the library's program with the creator account and calls it as the escrow. A copy that
// runs such a call (a self-call's) needs both handed to it, and so does a child created with `new`.
library LinkedAuthoritiesLib {
    function twice(uint256 x) public pure returns (uint256) {
        return 2 * x;
    }
}

// Calls itself: its compile needs --self-calls or --delegatable.
contract SelfCallsLinkedLibrary {
    function viaLibrary(uint256 x) external pure returns (uint256) {
        return LinkedAuthoritiesLib.twice(x);
    }

    function selfViaLibrary(uint256 x) external view returns (uint256) {
        return this.viaLibrary(x);
    }
}

contract ChildCallsLinkedLibrary {
    function run(uint256 x) external pure returns (uint256) {
        return LinkedAuthoritiesLib.twice(x);
    }
}

contract CreatesChildCallingLinkedLibrary {
    function make() external returns (address) {
        return address(new ChildCallsLinkedLibrary());
    }
}

// The child's app id of the library comes from its creator, which hands it over at creation.
contract CreatesAndRunsChild {
    function makeAndRun(uint256 x) external returns (uint256) {
        return new ChildCallsLinkedLibrary().run(x);
    }
}

// A contract that does not call the library but creates one that does keeps the id and hands it on.
contract MiddleCreatesChild {
    function make() external returns (address) {
        return address(new ChildCallsLinkedLibrary());
    }
}

contract CreatesMiddle {
    function make() external returns (address) {
        return address(new MiddleCreatesChild());
    }
}
