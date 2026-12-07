// SPDX-License-Identifier: MIT
pragma solidity ^0.8.26;

error At(uint256 position);

/// The two operands of `+` with every kind of operand on each side: a call that writes state, a plain read, and
/// operands whose value needs a check first (256-bit `-`, `/`, `%`, `uint8` arithmetic, an index, a conditional),
/// then operands that fail. Every function sets the state it reads.
/// Expected values: solc 0.8.38 on py-evm, one per pipeline (test_evaluation_order.py).
contract EvaluationOrderAddition {
    uint256 total;
    uint256 zero;
    uint8 small;
    uint256[4] table;

    function burn() internal returns (uint256) { total -= 1; return total; }
    function bump() internal returns (uint8) { small += 1; return small; }
    function fail(uint256 position) internal pure returns (uint256) { revert At(position); }

    function add_call_read() external returns (uint256) { total = 10; return burn() + total; }
    function add_read_call() external returns (uint256) { total = 10; return total + burn(); }
    function add_call_sub() external returns (uint256) { total = 10; return burn() + (total - 1); }
    function add_sub_call() external returns (uint256) { total = 10; return (total - 1) + burn(); }
    function add_call_div() external returns (uint256) { total = 10; return burn() + total / 2; }
    function add_div_call() external returns (uint256) { total = 10; return total / 2 + burn(); }
    function add_call_mod() external returns (uint256) { total = 10; return burn() + total % 7; }
    function add_mod_call() external returns (uint256) { total = 10; return total % 7 + burn(); }
    function add_call_narrow() external returns (uint8) { small = 5; return bump() + (small + 1); }
    function add_narrow_call() external returns (uint8) { small = 5; return (small + 1) + bump(); }
    function add_call_index() external returns (uint256) {
        total = 10;
        table = [uint256(10), 20, 30, 40];
        return burn() + table[total - 7];
    }
    function add_index_call() external returns (uint256) {
        total = 10;
        table = [uint256(10), 20, 30, 40];
        return table[total - 7] + burn();
    }
    function add_call_conditional() external returns (uint256) { total = 10; return burn() + (total > 9 ? 100 : 200); }
    function add_conditional_call() external returns (uint256) { total = 10; return (total > 9 ? 100 : 200) + burn(); }

    // Operands that are operations themselves.
    function add_call_product() external returns (uint256) { total = 10; return burn() + total * burn(); }
    function add_three_calls() external returns (uint256) { total = 10; return burn() * 100 + burn() * 10 + burn(); }
    function add_call_sum() external returns (uint256) { total = 10; return burn() * (burn() + (total - 1)); }

    // Which failure is reported.
    function add_fail_fail() external returns (uint256) { total = 10; return fail(1) + fail(2); }
    function add_fail_div() external returns (uint256) { total = 10; return fail(1) + total / zero; }
    function add_div_fail() external returns (uint256) { total = 10; return total / zero + fail(2); }
    function add_fail_index() external returns (uint256) { total = 10; return fail(1) + table[total]; }
    function add_index_fail() external returns (uint256) { total = 10; return table[total] + fail(2); }
    function add_fail_sub() external returns (uint256) { total = 10; return fail(1) + (zero - total); }
    function add_sub_fail() external returns (uint256) { total = 10; return (zero - total) + fail(2); }
}
