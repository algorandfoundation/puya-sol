// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// An internal function pointer called inside a library, to library functions with named return lists.
library Curve {
    function up(int256 x) internal pure returns (int256 y, int256 a, int256 b) { return (x + 1, x, 2); }
    function down(int256 x) internal pure returns (int256 y, int256 a, int256 b) { return (x - 1, x, 3); }
    function pick(int256 x, bool p) internal pure returns (int256 r, int256 a, int256 b) {
        function(int256) pure returns (int256, int256, int256) g;
        if (p) g = up; else g = down;
        (r, a, b) = g(x);
    }
    function named(int256 x) internal pure returns (int256 y) { y = x * 2; }
    function one(int256 x, bool p) internal pure returns (int256) {
        function(int256) pure returns (int256) g = p ? named : negate;
        return g(x);
    }
    function negate(int256 x) internal pure returns (int256 y) { y = -x; }
}

contract Pools {
    function pick(int256 x, bool p) external pure returns (int256 r, int256 a, int256 b) { return Curve.pick(x, p); }
    function first(int256 x, bool p) external pure returns (int256 r) { (r, , ) = Curve.pick(x, p); }
    function one(int256 x, bool p) external pure returns (int256) { return Curve.one(x, p); }
}
