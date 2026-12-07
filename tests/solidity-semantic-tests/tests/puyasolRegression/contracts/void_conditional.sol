// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// A conditional whose branches return nothing (`c ? _pause() : _unpause();`,
// `return c ? f() : g();` in a function returning nothing): solc types both
// branches as the empty tuple, so it is an if/else of two statements.
library VoidConditionalLib {
    function touch(uint256[] storage a, uint256 v) internal { a.push(v); }
}

contract VoidConditional {
    uint256 public count;
    uint256[] public log;
    bool public paused;

    modifier tick(bool c) {
        c ? _inc(10) : _inc(20);
        _;
    }

    constructor() {
        count == 0 ? _inc(1) : _inc(2);
    }

    function _inc(uint256 by) internal { count += by; }
    function _pause() internal { paused = true; }
    function _unpause() internal { paused = false; }
    function _nothing() internal pure {}

    function statement(bool c) external { c ? _pause() : _unpause(); }
    function returned(bool c) external { return c ? _pause() : _unpause(); }
    function returnedPlain() external { return _unpause(); }
    function nested(bool a, bool b) external { a ? b ? _inc(1) : _inc(2) : _inc(3); }
    function withEffects(bool c, uint256 x) external { c ? _inc(x++) : _inc(x + 100); log.push(x); }
    function inModifier(bool c) external tick(c) {}
    function libraryCall(bool c, uint256 v) external { c ? VoidConditionalLib.touch(log, v) : _nothing(); }
    function logLength() external view returns (uint256) { return log.length; }
}
