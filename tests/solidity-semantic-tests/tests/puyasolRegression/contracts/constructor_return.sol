// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

/// A constructor's `return` leaves only that constructor; the rest of the
/// chain (derived bodies and their initializers) still runs.
contract Base {
    uint256 public log;
    mapping(uint256 => uint256) public m;

    constructor(uint256 x) {
        m[1] = 1;
        log = 1;
        if (x == 5) return;
        log = 99;
    }
}

contract Derived is Base {
    address public owner;
    uint256 public tail = 3;

    constructor() Base(5) {
        log = log * 10 + 2;
        owner = msg.sender;
    }
}

contract Forwarding is Base {
    constructor(uint256 x) Base(x) { log = log * 10 + 4; }
}

contract EarlyDerived is Base {
    uint256 public e;

    constructor(uint256 x) Base(1) {
        if (x == 1) return;
        e = x;
    }
}

contract Plain {
    uint256 public v;

    constructor(uint256 a) {
        if (a == 0) return;
        v = a;
    }
}
