// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

// puyasolRegression — NOT an o.g. semantic test.
// Modifiers whose body is a check followed by a final `_` are pure guards:
// one shared subroutine per definition, called before the next link. Guards
// with arguments, ternary arguments, chains mixing pure and impure modifiers,
// an overridden virtual guard, and the shapes that stay inlined (`_` inside
// an if, two placeholders, code after `_`, a single use, a body reaching a
// Yul calldata consumer).
contract GuardBase {
    error NotOwner(address caller);
    error Zero();
    error Capped(uint256 value, uint256 max);
    error Inactive();

    address public owner;
    uint256 public entered; // keeps `owner` alone in its slot (an ARC4 address is 32 bytes)
    bool public active = true;
    uint256 public calls;

    constructor() { owner = msg.sender; }

    modifier onlyOwner() {
        if (msg.sender != owner) revert NotOwner(msg.sender);
        _;
    }
    modifier notZero(uint256 v) {
        if (v == 0) revert Zero();
        _;
    }
    modifier whenActive() virtual {
        if (!active) revert Inactive();
        _;
    }
    // A single use (function b): inlined, a shared body would only add a call.
    modifier capped(uint256 v, uint256 max) {
        if (v > max) revert Capped(v, max);
        _;
    }
    // Code after `_`: not a pure guard.
    modifier counting() {
        entered += 1;
        _;
        entered -= 1;
    }
    // `_` inside a branch: not a pure guard.
    modifier onlyIfActiveElseSkip() {
        if (active) { _; } else { calls = 99; }
    }
    // Two placeholders: not a pure guard.
    modifier twice() {
        _;
        _;
    }
}

contract GuardSharing is GuardBase {
    function setActive(bool a) external onlyOwner { active = a; }
    function setOwner(address o) external onlyOwner { owner = o; }

    function a(uint256 x) external onlyOwner notZero(x) returns (uint256) { calls += 1; return x + 1; }
    function b(uint256 x, uint256 y) external notZero(x > y ? x : y) capped(x, 10) returns (uint256) { return x * y; }
    function c(uint256 x) external notZero(x) onlyOwner counting returns (uint256) { return entered * 100 + x; }
    function d(uint256 x) external counting notZero(x) returns (uint256) { return entered * 100 + x; }
    function e() external onlyIfActiveElseSkip returns (uint256) { calls += 1; return calls; }
    function f() external twice returns (uint256) { calls += 1; return calls; }
    function g(uint256[] memory xs) external whenActive notZero(xs.length) returns (uint256) { return xs[0]; }
    function h(uint256 x) external payable notZero(msg.value) returns (uint256) { return x + msg.value; }
}

contract GuardOverride is GuardSharing {
    bool public strict = true;
    modifier whenActive() override {
        if (!active || !strict) revert Inactive();
        _;
    }
    function setStrict(bool s) external onlyOwner { strict = s; }
    function k(uint256 x) external whenActive returns (uint256) { return x * 3; }
}

// ERC-2771 shape: the guard's callee reads calldata in Yul, so the function
// carries a calldata frame the shared guard would lack; both stay inlined.
contract GuardCalldata {
    address public owner;
    uint256 public calls; // keeps `owner` alone in its slot (an ARC4 address is 32 bytes)
    bool public forwarded;

    constructor() { owner = msg.sender; }

    function _msgSender() internal view returns (address sender) {
        if (forwarded) {
            assembly { sender := shr(96, calldataload(sub(calldatasize(), 20))) }
        } else {
            sender = msg.sender;
        }
    }
    modifier onlyOwner() {
        require(_msgSender() == owner, "not owner");
        _;
    }
    modifier sigKnown() {
        require(msg.sig != bytes4(0), "sig");
        _;
    }
    function p(uint256 x) external onlyOwner sigKnown returns (uint256) { calls += 1; return x + 1; }
    function q(uint256 x) external onlyOwner sigKnown returns (uint256) { calls += 2; return x + 2; }
}

// msg.sig / msg.data guards without any calldata frame share their body.
contract GuardMessage {
    uint256 public calls;

    modifier sigKnown() {
        require(msg.sig != bytes4(0), "sig");
        _;
    }
    modifier hasSelector() {
        require(msg.data.length >= 4, "data");
        _;
    }
    function p(uint256 x) external sigKnown hasSelector returns (uint256) { calls += 1; return x + 1; }
    function q(uint256 x) external sigKnown hasSelector returns (uint256) { calls += 2; return x + 2; }
}
