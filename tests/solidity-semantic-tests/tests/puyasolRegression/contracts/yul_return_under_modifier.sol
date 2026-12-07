// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

/// A Yul `return` in the body of a public or external function that has a modifier ends the whole call: what the
/// modifier has after `_` does not run, and a second `_` does not run the body again.
contract YulReturnUnderModifier {
    uint256 public counter;
    uint256 public runs;
    uint256 public marks;

    modifier twice() { _; _; }
    modifier bounded() { _; require(counter < 100, "bound"); }
    modifier marked() { _; marks += 1; }
    modifier positive(uint256 x) { require(x > 0, "zero"); _; }

    function state() external view returns (uint256, uint256, uint256) { return (counter, runs, marks); }

    function repeated(uint256 x) external twice returns (uint256) {
        runs += 1;
        assembly { mstore(0, x) return(0, 0x20) }
    }

    function checked(uint256 x) external bounded returns (uint256 r) {
        counter = x;
        assembly { mstore(0, x) return(0, 0x20) }
    }

    function throughYulFunction(uint256 x) external bounded returns (uint256 r) {
        counter = x;
        assembly {
            function out(v) { mstore(0, v) return(0, 0x20) }
            out(x)
        }
    }

    function sized(uint256 x, uint256 n) external bounded returns (uint256) {
        counter = x;
        assembly { mstore(0, x) return(0, n) }
    }

    function pair(uint256 x) external bounded returns (uint256, uint8) {
        counter = x;
        assembly { mstore(0, x) mstore(0x20, 7) return(0, 0x40) }
    }

    function conditional(uint256 x, bool early) external bounded returns (uint256 r) {
        counter = x;
        r = 7;
        assembly { if early { mstore(0, x) return(0, 0x20) } }
    }

    function nested(uint256 x) external marked bounded returns (uint256) {
        counter = x;
        assembly { mstore(0, x) return(0, 0x20) }
    }

    function guarded(uint256 x) external positive(x) marked returns (uint256) {
        counter = x;
        assembly { mstore(0, x) return(0, 0x20) }
    }

    // Nothing follows the body: a return from its frame and the end of the call are the same.
    function guardedOnly(uint256 x) external positive(x) returns (uint256) {
        counter = x;
        assembly { mstore(0, x) return(0, 0x20) }
    }

    // No declared result: the bytes are returned as they are.
    function quiet(uint256 x) external bounded {
        counter = x;
        assembly { mstore(0, x) return(0, 0x20) }
    }

    // Reached by an internal call too: the return ends the caller's call.
    function inner(uint256 x) public bounded returns (uint256) {
        counter = x;
        assembly { mstore(0, x) return(0, 0x20) }
    }

    function outer(uint256 x) external returns (uint256) { return inner(x) + 1; }
}
