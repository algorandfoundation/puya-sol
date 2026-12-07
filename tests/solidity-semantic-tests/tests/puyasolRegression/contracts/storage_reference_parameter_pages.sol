// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// Storage-reference parameters that every call passes the same declared slot, in a library function, a free
// function and an internal function, and one parameter called with two slots.
library Counter {
    struct Small { uint8 x; uint8 y; }
    function bump(Small storage s) internal returns (uint256) { return ++s.x; }
}

function bumpFree(Counter.Small storage s) returns (uint256) { return ++s.y; }

contract Pages {
    using Counter for Counter.Small;
    Counter.Small one;
    Counter.Small two;

    function bumpOwn(Counter.Small storage s) internal returns (uint256) { s.x += 2; return s.x; }
    function both(Counter.Small storage s) internal view returns (uint256) { return s.x + s.y; }

    function run() external returns (uint256 a, uint256 b, uint256 c, uint256 d, uint256 e) {
        a = one.bump();
        b = bumpFree(one);
        c = bumpOwn(one);
        d = both(one);
        e = both(two);
    }
}
