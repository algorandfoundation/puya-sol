// SPDX-License-Identifier: MIT
pragma solidity ^0.8.26;

error At(uint256 position);

/// Tuples: as a `return`, as the value of a declaration and of an assignment, nested, with omitted components,
/// as a statement, and assignments whose targets have effects (`(slots[next()], slots[next()]) = (burn(), burn())`).
/// Each component is a call that writes state, an operand whose value needs a check first, or one that fails.
/// `next` returns a counter and advances it. Every function sets the state it reads.
/// Expected values: solc 0.8.38 on py-evm, one per pipeline (test_evaluation_order.py).
contract EvaluationOrderTuple {
    struct Record { uint256 a; uint256 b; }

    uint256 total;
    uint256 zero;
    uint256 cursor;
    uint8 small;
    uint256 x;
    uint256[4] slots;
    mapping(uint256 => uint256) map;
    Record record;

    function burn() internal returns (uint256) { total -= 1; return total; }
    function bump() internal returns (uint8) { small += 1; return small; }
    function next() internal returns (uint256) { return cursor++; }
    function fail(uint256 position) internal pure returns (uint256) { revert At(position); }
    function pair() internal returns (uint256, uint256) { return (burn(), total - 1); }
    function fill() internal { cursor = 0; total = 10; slots = [uint256(1), 2, 3, 4]; }

    function return_call_sub() external returns (uint256, uint256) { total = 10; return (burn(), total - 1); }
    function return_sub_call() external returns (uint256, uint256) { total = 10; return (total - 1, burn()); }
    function return_read_call_sub() external returns (uint256, uint256, uint256) {
        total = 10;
        return (total, burn(), total - 1);
    }
    function return_call_div() external returns (uint256, uint256) { total = 10; return (burn(), total / 2); }
    function return_call_mod() external returns (uint256, uint256) { total = 10; return (burn(), total % 7); }
    function return_call_narrow() external returns (uint8, uint8) { small = 5; return (bump(), small + 1); }
    function return_call_index() external returns (uint256, uint256) { fill(); return (burn(), slots[total - 8]); }
    function return_call_conditional() external returns (uint256, uint256) {
        total = 10;
        return (burn(), total > 9 ? 1 : 2);
    }
    function return_call_call_sum() external returns (uint256, uint256) { total = 10; return (burn(), burn() + total); }
    function return_post_read_pre() external returns (uint256, uint256, uint256) { x = 1; return (x++, x, ++x); }
    function return_read_assignment() external returns (uint256, uint256) { x = 1; return (x, x = 7); }
    function return_nested_call() external returns (uint256, uint256) { total = 10; return pair(); }
    function return_fail_fail() external pure returns (uint256, uint256) { return (fail(1), fail(2)); }
    function return_fail_div() external returns (uint256, uint256) { total = 10; return (fail(1), total / zero); }
    function return_div_fail() external returns (uint256, uint256) { total = 10; return (total / zero, fail(2)); }

    function declare_call_sub() external returns (uint256, uint256) {
        total = 10;
        (uint256 a, uint256 b) = (burn(), total - 1);
        return (a, b);
    }
    function declare_sub_call() external returns (uint256, uint256) {
        total = 10;
        (uint256 a, uint256 b) = (total - 1, burn());
        return (a, b);
    }
    function declare_omitted_middle() external returns (uint256, uint256, uint256) {
        total = 10;
        (uint256 a, , uint256 c) = (burn(), burn(), total - 1);
        return (a, c, total);
    }
    function declare_omitted_fail() external returns (uint256) {
        total = 10;
        (uint256 a, ) = (burn(), fail(2));
        return a;
    }
    function declare_from_call() external returns (uint256, uint256, uint256) {
        total = 10;
        (uint256 a, uint256 b) = pair();
        return (a, b, total);
    }
    function declare_fail_div() external returns (uint256, uint256) {
        total = 10;
        (uint256 a, uint256 b) = (fail(1), total / zero);
        return (a, b);
    }

    function assign_call_sub() external returns (uint256 a, uint256 b) { total = 10; (a, b) = (burn(), total - 1); }
    function assign_sub_call() external returns (uint256 a, uint256 b) { total = 10; (a, b) = (total - 1, burn()); }
    function assign_nested() external returns (uint256 a, uint256 b, uint256 c) {
        total = 10;
        (a, (b, c)) = (burn(), (total - 1, burn()));
    }
    function assign_omitted_first() external returns (uint256 b, uint256) {
        total = 10;
        (, b) = (burn(), total - 1);
        return (b, total);
    }
    function assign_omitted_middle() external returns (uint256 a, uint256 c, uint256) {
        total = 10;
        (a, , c) = (burn(), burn(), total - 1);
        return (a, c, total);
    }
    function assign_swap_locals() external pure returns (uint256 a, uint256 b) { a = 1; b = 2; (a, b) = (b, a); }
    function assign_swap_storage() external returns (uint256, uint256) {
        fill();
        (slots[0], slots[1]) = (slots[1], slots[0]);
        return (slots[0], slots[1]);
    }
    function assign_rotate() external pure returns (uint256 a, uint256 b) { a = 1; b = 2; (a, b) = (b, a + b); }
    function assign_same_target() external returns (uint256) { total = 10; (x, x) = (burn(), burn()); return x; }
    function assign_from_call() external returns (uint256 a, uint256 b) { total = 10; (a, b) = pair(); }

    // Targets with effects.
    function assign_targets_next_next() external returns (uint256, uint256, uint256, uint256) {
        fill();
        (slots[next()], slots[next()]) = (burn(), burn());
        return (slots[0], slots[1], cursor, total);
    }
    function assign_targets_and_values_next() external returns (uint256, uint256, uint256, uint256) {
        fill();
        (slots[next()], slots[next()]) = (next() + 5, next() + 5);
        return (slots[0], slots[1], slots[2], slots[3]);
    }
    function assign_target_read_value_next() external returns (uint256, uint256, uint256) {
        fill();
        (slots[cursor], x) = (next() + 5, cursor);
        return (slots[0], slots[1], x);
    }
    function assign_target_sub_value_call() external returns (uint256, uint256, uint256) {
        fill();
        (slots[total - 9], x) = (burn(), total - 1);
        return (slots[0], slots[1], x);
    }
    function assign_targets_mapping_next() external returns (uint256, uint256, uint256) {
        cursor = 0;
        map[0] = 0;
        map[1] = 0;
        map[2] = 0;
        (map[next()], map[next()]) = (next() + 5, 9);
        return (map[0], map[1], map[2]);
    }
    function assign_targets_member_index() external returns (uint256, uint256, uint256) {
        fill();
        delete record;
        (record.b, slots[next()]) = (next() + 5, next() + 5);
        return (record.b, slots[0], slots[2]);
    }
    function assign_targets_memory_next() external returns (uint256, uint256, uint256) {
        cursor = 0;
        uint256[4] memory m;
        (m[next()], m[next()]) = (next() + 5, next() + 5);
        return (m[0], m[2], m[3]);
    }
    function assign_targets_from_call() external returns (uint256, uint256, uint256, uint256) {
        fill();
        (slots[total - 9], slots[total - 8]) = pair();
        return (slots[0], slots[1], slots[2], slots[3]);
    }
    function assign_target_bound_after_value() external returns (uint256, uint256) {
        fill();
        total = 4;
        (slots[total], x) = (burn(), 1);
        return (slots[3], x);
    }
    function assign_targets_fail_values_fail() external returns (uint256) {
        (slots[fail(1)], slots[fail(2)]) = (fail(3), fail(4));
        return 0;
    }
    function assign_targets_fail() external returns (uint256) {
        total = 10;
        (slots[fail(1)], slots[fail(2)]) = (burn(), total - 1);
        return 0;
    }
    function assign_target_bound_target_fail() external returns (uint256) {
        total = 10;
        (slots[total], slots[fail(2)]) = (burn(), total - 1);
        return 0;
    }

    function statement_call_fail() external returns (uint256) { total = 10; (burn(), fail(2)); return total; }
    function statement_calls() external returns (uint256) { total = 10; (burn(), burn() - 8); return total; }
    function parenthesized_operands() external returns (uint256) { total = 10; return ((burn()) + ((total - 1))); }
    function tuple_of_memory_and_write() external pure returns (uint256[] memory, uint256) {
        uint256[] memory v = new uint256[](1);
        return (v, v[0] = 5);
    }
    function tuple_of_storage_and_write() external returns (uint256[4] memory, uint256) {
        fill();
        return (slots, slots[0] = 9);
    }
}
