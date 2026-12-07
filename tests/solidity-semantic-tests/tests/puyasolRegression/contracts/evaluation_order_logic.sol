// SPDX-License-Identifier: MIT
pragma solidity ^0.8.26;

error At(uint256 position);

/// `&&`, `||` and the conditional operator: which operands run, and in which order, when an operand is a call
/// that writes state, an operand whose value needs a check first, or one that fails. `vote` counts its calls in
/// `total`, which the functions return beside the value. Every function sets the state it reads.
/// Expected values: solc 0.8.38 on py-evm, one per pipeline (test_evaluation_order.py).
contract EvaluationOrderLogic {
    uint256 total;
    uint256 zero;
    uint256[4] table;

    function burn() internal returns (uint256) { total -= 1; return total; }
    function vote(bool value) internal returns (bool) { total -= 1; return value; }
    function fail(uint256 position) internal pure returns (uint256) { revert At(position); }

    function and_true_true() external returns (bool r, uint256) {
        total = 10;
        r = vote(true) && vote(true);
        return (r, total);
    }
    function and_false_true() external returns (bool r, uint256) {
        total = 10;
        r = vote(false) && vote(true);
        return (r, total);
    }
    function and_call_sub() external returns (bool r, uint256) {
        total = 10;
        r = vote(true) && total - 1 == 8;
        return (r, total);
    }
    function and_sub_call() external returns (bool r, uint256) {
        total = 10;
        r = total - 1 == 9 && vote(true);
        return (r, total);
    }
    function and_call_read() external returns (bool r, uint256) {
        total = 10;
        r = vote(true) && total == 9;
        return (r, total);
    }
    function and_three() external returns (bool r, uint256) {
        total = 10;
        r = vote(true) && vote(false) && vote(true);
        return (r, total);
    }
    function and_false_fail() external returns (bool r, uint256) {
        total = 10;
        r = vote(false) && fail(2) == 0;
        return (r, total);
    }
    function and_false_div() external returns (bool r, uint256) {
        total = 10;
        r = vote(false) && total / zero == 0;
        return (r, total);
    }
    function and_false_index() external returns (bool r, uint256) {
        total = 10;
        r = vote(false) && table[total] == 0;
        return (r, total);
    }
    function and_true_fail() external returns (bool r, uint256) {
        total = 10;
        r = vote(true) && fail(2) == 0;
        return (r, total);
    }
    function and_fail_fail() external returns (bool r, uint256) {
        total = 10;
        r = fail(1) == 0 && fail(2) == 0;
        return (r, total);
    }
    function and_div_fail() external returns (bool r, uint256) {
        total = 10;
        r = total / zero == 0 && fail(2) == 0;
        return (r, total);
    }

    function or_true_false() external returns (bool r, uint256) {
        total = 10;
        r = vote(true) || vote(false);
        return (r, total);
    }
    function or_false_true() external returns (bool r, uint256) {
        total = 10;
        r = vote(false) || vote(true);
        return (r, total);
    }
    function or_call_sub() external returns (bool r, uint256) {
        total = 10;
        r = vote(false) || total - 1 == 8;
        return (r, total);
    }
    function or_sub_call() external returns (bool r, uint256) {
        total = 10;
        r = total - 1 == 9 || vote(false);
        return (r, total);
    }
    function or_true_fail() external returns (bool r, uint256) {
        total = 10;
        r = vote(true) || fail(2) == 0;
        return (r, total);
    }
    function or_true_div() external returns (bool r, uint256) {
        total = 10;
        r = vote(true) || total / zero == 0;
        return (r, total);
    }
    function or_false_fail() external returns (bool r, uint256) {
        total = 10;
        r = vote(false) || fail(2) == 0;
        return (r, total);
    }
    function or_fail_fail() external returns (bool r, uint256) {
        total = 10;
        r = fail(1) == 0 || fail(2) == 0;
        return (r, total);
    }
    function or_then_and() external returns (bool r, uint256) {
        total = 10;
        r = vote(true) || vote(false) && vote(false);
        return (r, total);
    }
    function or_inside_and() external returns (bool r, uint256) {
        total = 10;
        r = (vote(false) || vote(true)) && vote(false);
        return (r, total);
    }
    function not_call_and_sub() external returns (bool r, uint256) {
        total = 10;
        r = !vote(false) && total - 1 == 8;
        return (r, total);
    }
    function eq_and_or() external returns (bool r, uint256) {
        total = 10;
        r = (vote(false) && vote(true)) == (total == 9 || vote(false));
        return (r, total);
    }
    function and_as_operand() external returns (uint256) {
        total = 10;
        return burn() * 10 + (vote(true) && total - 1 == 7 ? 1 : 0);
    }

    function conditional_true() external returns (uint256 r, uint256) {
        total = 10;
        r = vote(true) ? burn() : burn() + 100;
        return (r, total);
    }
    function conditional_false() external returns (uint256 r, uint256) {
        total = 10;
        r = vote(false) ? burn() : burn() + 100;
        return (r, total);
    }
    function conditional_call_sub_true() external returns (uint256) {
        total = 10;
        return burn() > 8 ? total - 1 : total + 1;
    }
    function conditional_call_sub_false() external returns (uint256) {
        total = 10;
        return burn() > 9 ? total - 1 : total + 1;
    }
    function conditional_call_read() external returns (uint256) { total = 10; return burn() > 8 ? total : 0; }
    function conditional_sub_call() external returns (uint256) {
        total = 10;
        return total - 1 > 8 ? burn() : burn() + 100;
    }
    function conditional_true_fail() external returns (uint256) { total = 10; return vote(true) ? total : fail(3); }
    function conditional_false_fail() external returns (uint256) { total = 10; return vote(false) ? fail(2) : total; }
    function conditional_true_div() external returns (uint256) { total = 10; return vote(true) ? total : total / zero; }
    function conditional_false_index() external returns (uint256) {
        total = 10;
        return vote(false) ? table[total] : total;
    }
    function conditional_fail_fail_fail() external returns (uint256) {
        total = 10;
        return fail(1) == 0 ? fail(2) : fail(3);
    }
    function conditional_true_fail_fail() external returns (uint256) {
        total = 10;
        return vote(true) ? fail(2) : fail(3);
    }
    function conditional_false_fail_fail() external returns (uint256) {
        total = 10;
        return vote(false) ? fail(2) : fail(3);
    }
    function conditional_div_fail_fail() external returns (uint256) {
        total = 10;
        return total / zero == 0 ? fail(2) : fail(3);
    }
    function conditional_nested() external returns (uint256 r, uint256) {
        total = 10;
        r = vote(true) ? vote(false) ? burn() : burn() + 100 : burn() + 200;
        return (r, total);
    }
    function conditional_left_operand() external returns (uint256) {
        total = 10;
        return (vote(true) ? burn() : 0) + (total - 1);
    }
    function conditional_right_operand() external returns (uint256) {
        total = 10;
        return burn() * 10 + (vote(true) ? total - 1 : 0);
    }
    function conditional_tuple_true() external returns (uint256, uint256) {
        total = 10;
        (uint256 a, uint256 b) = vote(true) ? (burn(), total - 1) : (total - 1, burn());
        return (a, b);
    }
    function conditional_tuple_false() external returns (uint256, uint256) {
        total = 10;
        (uint256 a, uint256 b) = vote(false) ? (burn(), total - 1) : (total - 1, burn());
        return (a, b);
    }
    function conditional_index() external returns (uint256) {
        total = 10;
        table = [uint256(10), 20, 30, 40];
        return table[vote(true) ? total - 8 : fail(3)] + burn();
    }
}
