// SPDX-License-Identifier: MIT
pragma solidity ^0.8.26;

error At(uint256 position);

/// The two operands of the comparison, bitwise and shift operators: a call that writes state beside an operand
/// whose value needs a check first, two calls, and operands that fail. Every function sets the state it reads.
/// Expected values: solc 0.8.38 on py-evm, one per pipeline (test_evaluation_order.py).
contract EvaluationOrderComparison {
    uint256 total;
    uint256 zero;
    uint8 small;
    int256 delta;

    function burn() internal returns (uint256) { total -= 1; return total; }
    function bump() internal returns (uint8) { small += 1; return small; }
    function sink() internal returns (int256) { delta -= 1; return delta; }
    function fail(uint256 position) internal pure returns (uint256) { revert At(position); }

    function lt_call_read() external returns (bool) { total = 10; return burn() < total; }
    function gt_read_call() external returns (bool) { total = 10; return total > burn(); }
    function lt_call_sub() external returns (bool) { total = 10; return burn() < total - zero; }
    function lt_sub_call() external returns (bool) { total = 10; return total - 1 < burn(); }
    function lt_call_call() external returns (bool) { total = 10; return burn() < burn(); }
    function lt_fail_fail() external returns (bool) { total = 10; return fail(1) < fail(2); }
    function lt_fail_div() external returns (bool) { total = 10; return fail(1) < total / zero; }
    function lt_div_fail() external returns (bool) { total = 10; return total / zero < fail(2); }

    function gt_call_sub() external returns (bool) { total = 10; return burn() > total - 1; }
    function gt_sub_call() external returns (bool) { total = 10; return total - zero > burn(); }
    function gt_call_call() external returns (bool) { total = 10; return burn() > burn(); }
    function gt_fail_fail() external returns (bool) { total = 10; return fail(1) > fail(2); }

    function le_call_sub() external returns (bool) { total = 10; return burn() <= total - 1; }
    function le_sub_call() external returns (bool) { total = 10; return total - zero <= burn(); }
    function le_fail_fail() external returns (bool) { total = 10; return fail(1) <= fail(2); }

    function ge_call_sub() external returns (bool) { total = 10; return burn() >= total - zero; }
    function ge_sub_call() external returns (bool) { total = 10; return total - 1 >= burn(); }
    function ge_fail_fail() external returns (bool) { total = 10; return fail(1) >= fail(2); }

    function eq_call_sub() external returns (bool) { total = 10; return burn() == total - 1; }
    function eq_sub_call() external returns (bool) { total = 10; return total - 1 == burn(); }
    function eq_fail_fail() external returns (bool) { total = 10; return fail(1) == fail(2); }
    function eq_fail_div() external returns (bool) { total = 10; return fail(1) == total / zero; }
    function eq_div_fail() external returns (bool) { total = 10; return total / zero == fail(2); }

    function ne_call_sub() external returns (bool) { total = 10; return burn() != total - 1; }
    function ne_sub_call() external returns (bool) { total = 10; return total - 1 != burn(); }
    function ne_fail_fail() external returns (bool) { total = 10; return fail(1) != fail(2); }

    function signed_le_call_sub() external returns (bool) { delta = 6; return sink() <= delta - 1; }
    function signed_ge_sub_call() external returns (bool) { delta = 6; return delta - 1 >= sink(); }
    function bytes32_lt_call_sub() external returns (bool) {
        total = 10;
        return bytes32(burn()) < bytes32(total - zero);
    }
    function bytes32_or_call_sub() external returns (bytes32) {
        total = 10;
        return bytes32(burn()) | bytes32(total - 2);
    }
    function narrow_lt_call_add() external returns (bool) { small = 5; return bump() < small + 1; }
    function narrow_eq_add_call() external returns (bool) { small = 5; return small + 1 == bump(); }

    function and_call_sub() external returns (uint256) { total = 10; return burn() & (total - 1); }
    function and_sub_call() external returns (uint256) { total = 10; return (total - 1) & burn(); }
    function and_fail_fail() external returns (uint256) { total = 10; return fail(1) & fail(2); }
    function and_fail_div() external returns (uint256) { total = 10; return fail(1) & (total / zero); }
    function and_div_fail() external returns (uint256) { total = 10; return (total / zero) & fail(2); }

    function or_call_sub() external returns (uint256) { total = 10; return burn() | (total - 2); }
    function or_sub_call() external returns (uint256) { total = 10; return (total - 2) | burn(); }
    function or_fail_fail() external returns (uint256) { total = 10; return fail(1) | fail(2); }

    function xor_call_sub() external returns (uint256) { total = 10; return burn() ^ (total - 1); }
    function xor_sub_call() external returns (uint256) { total = 10; return (total - 1) ^ burn(); }
    function xor_fail_fail() external returns (uint256) { total = 10; return fail(1) ^ fail(2); }

    function not_call_and_read() external returns (uint256) { total = 10; return ~burn() & total; }

    function shl_call_sub() external returns (uint256) { total = 10; return burn() << (total - 8); }
    function shl_sub_call() external returns (uint256) { total = 10; return (total - 8) << burn(); }
    function shl_call_call() external returns (uint256) { total = 10; return burn() << burn(); }
    function shl_fail_fail() external returns (uint256) { total = 10; return fail(1) << fail(2); }
    function shl_fail_div() external returns (uint256) { total = 10; return fail(1) << (total / zero); }
    function shl_div_fail() external returns (uint256) { total = 10; return (total / zero) << fail(2); }

    function shr_call_sub() external returns (uint256) { total = 10; return burn() >> (total - 8); }
    function shr_div_call() external returns (uint256) { total = 4; return (1024 / total) >> burn(); }
    function shr_fail_fail() external returns (uint256) { total = 10; return fail(1) >> fail(2); }
    function sar_call_sub() external returns (int256) { delta = 6; return -sink() >> uint256(delta - 4); }
    function shl_narrow_amount() external returns (uint256) {
        total = 10;
        small = 1;
        return burn() << (small + bump());
    }
}
