// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// Parameters that carry the names of the locals of the inline signed division, modulo and shift bodies keep their
// values.
contract ParametersNamedLikeArithmeticLocals {
    // signed <=64-bit `/` by a constant: the inline body binds locals named __sdm64_<x>_<id>
    function f(int64 __sdm64_l_0, int64 b) external pure returns (int64) {
        int64 q = b / 3;
        return q + __sdm64_l_0;
    }
    // signed <=64-bit `>>` by a constant: inline locals __sar64_<x>_<id>
    function g(int64 __sar64_v_0, int64 b) external pure returns (int64) {
        int64 q = b >> 1;
        return q + __sar64_v_0;
    }
    function h(int64 __sdm64_m_1, int64 b) external pure returns (int64) {
        int64 q = b % 5;
        return q + __sdm64_m_1;
    }
}
