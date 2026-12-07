// SPDX-License-Identifier: MIT
pragma solidity ^0.8.26;

error At(uint256 position);

type Amount is uint256;

using {mixed as +, below as <, flipped as -} for Amount global;

function mixed(Amount a, Amount b) pure returns (Amount) {
    return Amount.wrap(Amount.unwrap(a) * 100 + Amount.unwrap(b));
}
function below(Amount a, Amount b) pure returns (bool) { return Amount.unwrap(a) < Amount.unwrap(b); }
function flipped(Amount a) pure returns (Amount) { return Amount.wrap(1000 - Amount.unwrap(a)); }

/// The two operands of `-`, `*`, `/`, `%` and `**`, on 256-bit, `uint8` and signed values, checked and unchecked,
/// and of operators bound to functions (`using {mixed as +} for Amount`): a call that writes state beside an
/// operand whose value needs a check first, and operands that fail. Every function sets the state it reads.
/// Expected values: solc 0.8.38 on py-evm, one per pipeline (test_evaluation_order.py).
contract EvaluationOrderArithmetic {
    uint256 total;
    uint256 zero;
    uint8 small;
    int256 delta;

    function burn() internal returns (uint256) { total -= 1; return total; }
    function bump() internal returns (uint8) { small += 1; return small; }
    function sink() internal returns (int256) { delta -= 1; return delta; }
    function fail(uint256 position) internal pure returns (uint256) { revert At(position); }
    function failNarrow(uint256 position) internal pure returns (uint8) { revert At(position); }
    function burnNarrow() internal returns (uint8) { total -= 1; return uint8(total); }
    function burnAmount() internal returns (Amount) { total -= 1; return Amount.wrap(total); }
    function failAmount(uint256 position) internal pure returns (Amount) { revert At(position); }

    function sub_call_read() external returns (uint256) { total = 10; return burn() - total; }
    function sub_read_call() external returns (uint256) { total = 10; return total - burn(); }
    function sub_call_call() external returns (uint256) { total = 10; return burn() - burn(); }
    function sub_call_sub() external returns (uint256) { total = 10; return burn() - (total - 1); }
    function sub_sub_call() external returns (uint256) { total = 10; return (total - 1) - burn(); }
    function sub_fail_fail() external returns (uint256) { total = 10; return fail(1) - fail(2); }

    function mul_call_sub() external returns (uint256) { total = 10; return burn() * (total - 1); }
    function mul_sub_call() external returns (uint256) { total = 10; return (total - 1) * burn(); }
    function mul_fail_fail() external returns (uint256) { total = 10; return fail(1) * fail(2); }

    function div_call_sub() external returns (uint256) { total = 10; return burn() / (total - 8); }
    function div_sub_call() external returns (uint256) { total = 10; return (total - 1) / burn(); }
    function div_fail_fail() external returns (uint256) { total = 10; return fail(1) / fail(2); }
    function div_fail_zero() external returns (uint256) { total = 10; return fail(1) / zero; }
    function div_zero_fail() external returns (uint256) { total = 10; return total / zero / fail(2); }

    function mod_call_sub() external returns (uint256) { total = 10; return burn() % (total - 2); }
    function mod_sub_call() external returns (uint256) { total = 10; return (total - 3) % burn(); }
    function mod_fail_fail() external returns (uint256) { total = 10; return fail(1) % fail(2); }

    function exp_call_sub() external returns (uint256) { total = 10; return burn() ** (total - 7); }
    function exp_sub_call() external returns (uint256) { total = 10; return (total - 7) ** burn(); }
    function exp_fail_fail() external returns (uint256) { total = 10; return fail(1) ** fail(2); }

    function narrow_sub_call_read() external returns (uint8) { small = 5; return bump() - small; }
    function narrow_mul_call_add() external returns (uint8) { small = 5; return bump() * (small + 1); }
    function narrow_mul_add_call() external returns (uint8) { small = 5; return (small + 1) * bump(); }
    function narrow_fail_overflow() external returns (uint8) { small = 5; return failNarrow(1) + (small + 251); }
    function narrow_overflow_fail() external returns (uint8) { small = 5; return (small + 251) + failNarrow(2); }

    function mixed_width_call_sub() external returns (uint256) { total = 10; return burnNarrow() * (total - 1); }
    function mixed_width_sub_call() external returns (uint256) { total = 10; return (total - 1) * burnNarrow(); }

    function signed_div_call_negation() external returns (int256) { delta = 6; return sink() / -delta; }
    function signed_negation_call_sub() external returns (int256) { delta = 6; return -sink() - (delta - 1); }
    function signed_mod_sub_call() external returns (int256) { delta = 6; return (delta - 10) % sink(); }

    function unchecked_add_call_sub() external returns (uint256) {
        total = 10;
        unchecked { return burn() + (total - 1); }
    }
    function unchecked_sub_call_call() external returns (uint256) {
        total = 10;
        unchecked { return burn() - burn(); }
    }
    function unchecked_sub_sub_call() external returns (uint256) {
        total = 10;
        unchecked { return (total - 1) - burn(); }
    }
    function unchecked_mul_call_sub() external returns (uint256) {
        total = 10;
        unchecked { return burn() * (total - 1); }
    }
    function unchecked_div_call_sub() external returns (uint256) {
        total = 10;
        unchecked { return burn() / (total - 8); }
    }
    function unchecked_mod_sub_call() external returns (uint256) {
        total = 10;
        unchecked { return (total - 3) % burn(); }
    }
    function unchecked_exp_call_sub() external returns (uint256) {
        total = 10;
        unchecked { return burn() ** (total - 7); }
    }
    function unchecked_narrow_call_add() external returns (uint8) {
        small = 5;
        unchecked { return bump() + (small + 250); }
    }
    function unchecked_fail_div() external returns (uint256) {
        total = 10;
        unchecked { return fail(1) - total / zero; }
    }
    function unchecked_div_fail() external returns (uint256) {
        total = 10;
        unchecked { return total / zero - fail(2); }
    }

    // An operator bound to a function is a call: `a + b` is `mixed(a, b)`, which is `a * 100 + b`.
    function operator_call_sub() external returns (uint256) {
        total = 10;
        return Amount.unwrap(burnAmount() + Amount.wrap(total - 1));
    }
    function operator_sub_call() external returns (uint256) {
        total = 10;
        return Amount.unwrap(Amount.wrap(total - 1) + burnAmount());
    }
    function operator_comparison_call_sub() external returns (bool) {
        total = 10;
        return burnAmount() < Amount.wrap(total - zero);
    }
    function operator_unary_call_sub() external returns (uint256) {
        total = 10;
        return Amount.unwrap(-burnAmount() + Amount.wrap(total - 1));
    }
    function operator_fail_fail() external pure returns (uint256) {
        return Amount.unwrap(failAmount(1) + failAmount(2));
    }
    function operator_fail_div() external returns (uint256) {
        total = 10;
        return Amount.unwrap(failAmount(1) + Amount.wrap(total / zero));
    }
}
