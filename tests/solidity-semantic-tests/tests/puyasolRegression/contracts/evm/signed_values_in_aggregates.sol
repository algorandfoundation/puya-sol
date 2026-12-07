// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// Negative values of narrow signed types as mapping keys, array and struct members, constants, immutables, event
// arguments and loop counters.
contract SignedValuesInAggregates {
    struct S { int8 a; int64 b; }
    event Ev(int8 a, int64 indexed b);
    mapping(int8 => uint256) m;
    mapping(int64 => int16) n;
    int8[] arr;
    int32[3] fixedArr;
    int16 sv = -5;
    int64 constant K = -9;
    int8 immutable imm = -7;
    function id8(int8 x) internal pure returns (int8) { return x; }
    function key() external returns (uint256, int16) { m[-1] = 11; n[-2] = -3; m[-128] += 1; return (m[-1] + m[-128], n[-2]); }
    function arrs() external returns (int8, int8, int32, int32) { arr.push(-1); arr.push(5); arr[1] = -128; fixedArr[2] = -2147483648; fixedArr[0] = -1; return (arr[0], arr[1], fixedArr[2], fixedArr[0]); }
    function mem() external pure returns (int8, int64, int8, int16) { S memory s = S(-1, -2); int8[2] memory t = [int8(-3), -4]; int16[] memory d = new int16[](2); d[1] = -6; return (s.a + t[1], s.b, t[0], d[1]); }
    function args() external pure returns (int8, int8) { return (id8(-128), id8(-1)); }
    function lits(bool c, int8 x) external pure returns (int8, int8, bool, bool, int64) { int8 y = c ? x : -1; (int8 p, int64 q) = (-2, -3); return (y, p, x == -1, x > -5, q); }
    function state() external returns (int16, int64, int8, int16) { int16 old = sv; sv = -32768; return (old, K, imm, sv); }
    function emits() external returns (int8) { emit Ev(-1, -2); return -1; }
    function unary(int8 x) external pure returns (int8, int8, int64) { return (-x + -1, ~x & -2, int64(x) * -1); }
    function loopdown() external pure returns (int256 acc) { for (int8 i = 3; i > -3; i--) { acc += i * -2; } }
}
