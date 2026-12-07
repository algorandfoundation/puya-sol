// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// Checked and unchecked add, sub, mul, increment, decrement, negation and bitwise not on int8, int32 and int64 at
// their limits.
contract SignedArithmeticEdges {
    function add_int8(int8 a, int8 b) external pure returns (int8) { return a + b; }
    function sub_int8(int8 a, int8 b) external pure returns (int8) { return a - b; }
    function uadd_int8(int8 a, int8 b) external pure returns (int8) { unchecked { return a + b; } }
    function usub_int8(int8 a, int8 b) external pure returns (int8) { unchecked { return a - b; } }
    function inc_int8(int8 a) external pure returns (int8) { return a + 1; }
    function dec_int8(int8 a) external pure returns (int8) { return a - 1; }
    function oneplus_int8(int8 a) external pure returns (int8) { return 1 + a; }
    function pp_int8(int8 a) external pure returns (int8) { a++; return a; }
    function mm_int8(int8 a) external pure returns (int8) { --a; return a; }
    function upp_int8(int8 a) external pure returns (int8) { unchecked { a++; return a; } }
    function umm_int8(int8 a) external pure returns (int8) { unchecked { a--; return a; } }
    function neg_int8(int8 a) external pure returns (int8) { return -a; }
    function uneg_int8(int8 a) external pure returns (int8) { unchecked { return -a; } }
    function not_int8(int8 a) external pure returns (int8) { return ~a; }
    function add_int32(int32 a, int32 b) external pure returns (int32) { return a + b; }
    function sub_int32(int32 a, int32 b) external pure returns (int32) { return a - b; }
    function uadd_int32(int32 a, int32 b) external pure returns (int32) { unchecked { return a + b; } }
    function usub_int32(int32 a, int32 b) external pure returns (int32) { unchecked { return a - b; } }
    function inc_int32(int32 a) external pure returns (int32) { return a + 1; }
    function dec_int32(int32 a) external pure returns (int32) { return a - 1; }
    function oneplus_int32(int32 a) external pure returns (int32) { return 1 + a; }
    function pp_int32(int32 a) external pure returns (int32) { a++; return a; }
    function mm_int32(int32 a) external pure returns (int32) { --a; return a; }
    function upp_int32(int32 a) external pure returns (int32) { unchecked { a++; return a; } }
    function umm_int32(int32 a) external pure returns (int32) { unchecked { a--; return a; } }
    function neg_int32(int32 a) external pure returns (int32) { return -a; }
    function uneg_int32(int32 a) external pure returns (int32) { unchecked { return -a; } }
    function not_int32(int32 a) external pure returns (int32) { return ~a; }
    function add_int64(int64 a, int64 b) external pure returns (int64) { return a + b; }
    function sub_int64(int64 a, int64 b) external pure returns (int64) { return a - b; }
    function uadd_int64(int64 a, int64 b) external pure returns (int64) { unchecked { return a + b; } }
    function usub_int64(int64 a, int64 b) external pure returns (int64) { unchecked { return a - b; } }
    function inc_int64(int64 a) external pure returns (int64) { return a + 1; }
    function dec_int64(int64 a) external pure returns (int64) { return a - 1; }
    function oneplus_int64(int64 a) external pure returns (int64) { return 1 + a; }
    function pp_int64(int64 a) external pure returns (int64) { a++; return a; }
    function mm_int64(int64 a) external pure returns (int64) { --a; return a; }
    function upp_int64(int64 a) external pure returns (int64) { unchecked { a++; return a; } }
    function umm_int64(int64 a) external pure returns (int64) { unchecked { a--; return a; } }
    function neg_int64(int64 a) external pure returns (int64) { return -a; }
    function uneg_int64(int64 a) external pure returns (int64) { unchecked { return -a; } }
    function not_int64(int64 a) external pure returns (int64) { return ~a; }
    function mul_int8(int8 a, int8 b) external pure returns (int8) { return a * b; }
    function umul_int8(int8 a, int8 b) external pure returns (int8) { unchecked { return a * b; } }
    function mul_int32(int32 a, int32 b) external pure returns (int32) { return a * b; }
    function umul_int32(int32 a, int32 b) external pure returns (int32) { unchecked { return a * b; } }
}
