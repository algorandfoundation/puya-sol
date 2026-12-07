// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// Checked signed `+`, `-` and `*` with a compile-time constant on one side: a literal, a negative literal,
// the type's own ends, a `constant` variable, an expression over one, and the compound assignments.
contract SignedArithmeticWithConstants {
    int256 constant FIVE256 = 5;
    int128 constant FIVE128 = 5;
    int64 constant FIVE64 = 5;
    function addOne256(int256 x) external pure returns (int256) { return x + 1; }
    function oneAdd256(int256 x) external pure returns (int256) { return 1 + x; }
    function addFive256(int256 x) external pure returns (int256) { return x + 5; }
    function fiveAdd256(int256 x) external pure returns (int256) { return 5 + x; }
    function addMinusFive256(int256 x) external pure returns (int256) { return x + (-5); }
    function minusFiveAdd256(int256 x) external pure returns (int256) { return (-5) + x; }
    function addZero256(int256 x) external pure returns (int256) { return x + 0; }
    function addMax256(int256 x) external pure returns (int256) { return x + type(int256).max; }
    function addMin256(int256 x) external pure returns (int256) { return x + type(int256).min; }
    function addNamed256(int256 x) external pure returns (int256) { return x + FIVE256; }
    function addFolded256(int256 x) external pure returns (int256) { return x + (FIVE256 * 2 - 3); }
    function subOne256(int256 x) external pure returns (int256) { return x - 1; }
    function subFive256(int256 x) external pure returns (int256) { return x - 5; }
    function fiveSub256(int256 x) external pure returns (int256) { return 5 - x; }
    function subMinusFive256(int256 x) external pure returns (int256) { return x - (-5); }
    function minusFiveSub256(int256 x) external pure returns (int256) { return (-5) - x; }
    function zeroSub256(int256 x) external pure returns (int256) { return 0 - x; }
    function subMax256(int256 x) external pure returns (int256) { return x - type(int256).max; }
    function subMin256(int256 x) external pure returns (int256) { return x - type(int256).min; }
    function maxSub256(int256 x) external pure returns (int256) { return type(int256).max - x; }
    function minSub256(int256 x) external pure returns (int256) { return type(int256).min - x; }
    function mulZero256(int256 x) external pure returns (int256) { return x * 0; }
    function mulOne256(int256 x) external pure returns (int256) { return x * 1; }
    function mulMinusOne256(int256 x) external pure returns (int256) { return x * (-1); }
    function mulTwo256(int256 x) external pure returns (int256) { return x * 2; }
    function mulThree256(int256 x) external pure returns (int256) { return x * 3; }
    function threeMul256(int256 x) external pure returns (int256) { return 3 * x; }
    function mulMinusThree256(int256 x) external pure returns (int256) { return x * (-3); }
    function minusThreeMul256(int256 x) external pure returns (int256) { return (-3) * x; }
    function mulMax256(int256 x) external pure returns (int256) { return x * type(int256).max; }
    function mulMin256(int256 x) external pure returns (int256) { return x * type(int256).min; }
    function mulNamed256(int256 x) external pure returns (int256) { return x * FIVE256; }
    function addAssign256(int256 x) external pure returns (int256) { x += 5; return x; }
    function subAssign256(int256 x) external pure returns (int256) { x -= 5; return x; }
    function mulAssign256(int256 x) external pure returns (int256) { x *= 3; return x; }
    function addOne128(int128 x) external pure returns (int128) { return x + 1; }
    function oneAdd128(int128 x) external pure returns (int128) { return 1 + x; }
    function addFive128(int128 x) external pure returns (int128) { return x + 5; }
    function fiveAdd128(int128 x) external pure returns (int128) { return 5 + x; }
    function addMinusFive128(int128 x) external pure returns (int128) { return x + (-5); }
    function minusFiveAdd128(int128 x) external pure returns (int128) { return (-5) + x; }
    function addZero128(int128 x) external pure returns (int128) { return x + 0; }
    function addMax128(int128 x) external pure returns (int128) { return x + type(int128).max; }
    function addMin128(int128 x) external pure returns (int128) { return x + type(int128).min; }
    function addNamed128(int128 x) external pure returns (int128) { return x + FIVE128; }
    function addFolded128(int128 x) external pure returns (int128) { return x + (FIVE128 * 2 - 3); }
    function subOne128(int128 x) external pure returns (int128) { return x - 1; }
    function subFive128(int128 x) external pure returns (int128) { return x - 5; }
    function fiveSub128(int128 x) external pure returns (int128) { return 5 - x; }
    function subMinusFive128(int128 x) external pure returns (int128) { return x - (-5); }
    function minusFiveSub128(int128 x) external pure returns (int128) { return (-5) - x; }
    function zeroSub128(int128 x) external pure returns (int128) { return 0 - x; }
    function subMax128(int128 x) external pure returns (int128) { return x - type(int128).max; }
    function subMin128(int128 x) external pure returns (int128) { return x - type(int128).min; }
    function maxSub128(int128 x) external pure returns (int128) { return type(int128).max - x; }
    function minSub128(int128 x) external pure returns (int128) { return type(int128).min - x; }
    function mulZero128(int128 x) external pure returns (int128) { return x * 0; }
    function mulOne128(int128 x) external pure returns (int128) { return x * 1; }
    function mulMinusOne128(int128 x) external pure returns (int128) { return x * (-1); }
    function mulTwo128(int128 x) external pure returns (int128) { return x * 2; }
    function mulThree128(int128 x) external pure returns (int128) { return x * 3; }
    function threeMul128(int128 x) external pure returns (int128) { return 3 * x; }
    function mulMinusThree128(int128 x) external pure returns (int128) { return x * (-3); }
    function minusThreeMul128(int128 x) external pure returns (int128) { return (-3) * x; }
    function mulMax128(int128 x) external pure returns (int128) { return x * type(int128).max; }
    function mulMin128(int128 x) external pure returns (int128) { return x * type(int128).min; }
    function mulNamed128(int128 x) external pure returns (int128) { return x * FIVE128; }
    function addAssign128(int128 x) external pure returns (int128) { x += 5; return x; }
    function subAssign128(int128 x) external pure returns (int128) { x -= 5; return x; }
    function mulAssign128(int128 x) external pure returns (int128) { x *= 3; return x; }
    function mulZero64(int64 x) external pure returns (int64) { return x * 0; }
    function mulOne64(int64 x) external pure returns (int64) { return x * 1; }
    function mulMinusOne64(int64 x) external pure returns (int64) { return x * (-1); }
    function mulTwo64(int64 x) external pure returns (int64) { return x * 2; }
    function mulThree64(int64 x) external pure returns (int64) { return x * 3; }
    function threeMul64(int64 x) external pure returns (int64) { return 3 * x; }
    function mulMinusThree64(int64 x) external pure returns (int64) { return x * (-3); }
    function minusThreeMul64(int64 x) external pure returns (int64) { return (-3) * x; }
    function mulMax64(int64 x) external pure returns (int64) { return x * type(int64).max; }
    function mulMin64(int64 x) external pure returns (int64) { return x * type(int64).min; }
    function mulNamed64(int64 x) external pure returns (int64) { return x * FIVE64; }
    function mulAssign64(int64 x) external pure returns (int64) { x *= 3; return x; }
}
