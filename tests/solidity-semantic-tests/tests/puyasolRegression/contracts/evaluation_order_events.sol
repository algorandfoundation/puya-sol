// SPDX-License-Identifier: MIT
pragma solidity ^0.8.26;

error At(uint256 position);
error Both(uint256 a, uint256 b);

/// The arguments of `emit`, of `revert Error(...)` and of `require(condition, Error(...))`, positional and named,
/// with indexed event parameters, and the message of `require` and `revert`. An event's parameters are compared
/// in declaration order, a custom error's by its payload. Every function sets the state it reads.
/// Expected values: solc 0.8.38 on py-evm, one per pipeline (test_evaluation_order.py).
contract EvaluationOrderEvents {
    event Pair(uint256 a, uint256 b);
    event Triple(uint256 a, uint256 b, uint256 c);
    event Marked(uint256 indexed a, uint256 b, uint256 indexed c);

    uint256 total;
    uint256 zero;

    function burn() internal returns (uint256) { total -= 1; return total; }
    function vote(bool value) internal returns (bool) { total -= 1; return value; }
    function fail(uint256 position) internal pure returns (uint256) { revert At(position); }
    function text() internal returns (string memory) { total -= 1; return total % 2 == 1 ? "odd" : "even"; }
    function failText(uint256 position) internal pure returns (string memory) { revert At(position); }

    function emit_read_call() external returns (uint256) { total = 10; emit Pair(total, burn()); return total; }
    function emit_call_sub() external returns (uint256) { total = 10; emit Pair(burn(), total - 1); return total; }
    function emit_sub_call() external returns (uint256) { total = 10; emit Pair(total - 1, burn()); return total; }
    function emit_call_sub_call() external returns (uint256) {
        total = 10;
        emit Triple(burn(), total - 1, burn());
        return total;
    }
    function emit_call_div_conditional() external returns (uint256) {
        total = 10;
        emit Triple(burn(), total / 2, total > 9 ? 1 : 2);
        return total;
    }
    function emit_named_call_sub() external returns (uint256) {
        total = 10;
        emit Pair({b: burn(), a: total - 1});
        return total;
    }
    function emit_indexed_call_sub_call() external returns (uint256) {
        total = 10;
        emit Marked(burn(), total - 1, burn());
        return total;
    }
    function emit_indexed_calls() external returns (uint256) {
        total = 10;
        emit Marked(burn(), burn(), burn());
        return total;
    }
    function emit_indexed_named() external returns (uint256) {
        total = 10;
        emit Marked({c: burn(), b: total - 1, a: burn()});
        return total;
    }
    function emit_twice() external returns (uint256) {
        total = 10;
        emit Pair(burn(), total - 1);
        emit Pair(total - 1, burn());
        return total;
    }
    function emit_fail_fail() external returns (uint256) { emit Pair(fail(1), fail(2)); return 0; }
    function emit_fail_div() external returns (uint256) { total = 10; emit Pair(fail(1), total / zero); return 0; }
    function emit_div_fail() external returns (uint256) { total = 10; emit Pair(total / zero, fail(2)); return 0; }
    function emit_indexed_fail_fail_fail() external returns (uint256) {
        emit Marked(fail(1), fail(2), fail(3));
        return 0;
    }
    function emit_indexed_div_fail_fail() external returns (uint256) {
        total = 10;
        emit Marked(total / zero, fail(2), fail(3));
        return 0;
    }

    function revert_read_call() external returns (uint256) { total = 10; revert Both(total, burn()); }
    function revert_call_sub() external returns (uint256) { total = 10; revert Both(burn(), total - 1); }
    function revert_sub_call() external returns (uint256) { total = 10; revert Both(total - 1, burn()); }
    function revert_named_call_sub() external returns (uint256) { total = 10; revert Both({b: burn(), a: total - 1}); }
    function revert_fail_fail() external pure returns (uint256) { revert Both(fail(1), fail(2)); }
    function revert_named_fail_fail() external pure returns (uint256) { revert Both({b: fail(2), a: fail(1)}); }
    function revert_fail_div() external returns (uint256) { total = 10; revert Both(fail(1), total / zero); }
    function revert_div_fail() external returns (uint256) { total = 10; revert Both(total / zero, fail(2)); }

    function require_false_read_call() external returns (uint256) {
        total = 10;
        require(vote(false), Both(total, burn()));
        return total;
    }
    function require_false_call_sub() external returns (uint256) {
        total = 10;
        require(vote(false), Both(burn(), total - 1));
        return total;
    }
    function require_false_sub_call() external returns (uint256) {
        total = 10;
        require(vote(false), Both(total - 1, burn()));
        return total;
    }
    function require_false_named_call_sub() external returns (uint256) {
        total = 10;
        require(vote(false), Both({b: burn(), a: total - 1}));
        return total;
    }
    function require_true_call_sub() external returns (uint256) {
        total = 10;
        require(vote(true), Both(burn(), total - 1));
        return total;
    }
    function require_sub_call() external returns (uint256) {
        total = 10;
        require(total - 1 == 8, Both(burn(), total));
        return total;
    }
    function require_true_fail_fail() external returns (uint256) {
        total = 10;
        require(vote(true), Both(fail(2), fail(3)));
        return total;
    }
    function require_fail_fail_fail() external pure returns (uint256) {
        require(fail(1) == 0, Both(fail(2), fail(3)));
        return 0;
    }
    function require_false_fail_div() external returns (uint256) {
        total = 10;
        require(vote(false), Both(fail(2), total / zero));
        return total;
    }
    function require_div_fail_fail() external returns (uint256) {
        total = 10;
        require(total / zero == 0, Both(fail(2), fail(3)));
        return total;
    }

    function require_true_message_call() external returns (uint256) {
        total = 10;
        require(vote(true), text());
        return total;
    }
    function require_false_message_call() external returns (uint256) {
        total = 10;
        require(vote(false), text());
        return total;
    }
    function require_sub_message_call() external returns (uint256) {
        total = 10;
        require(total - 1 == 8, text());
        return total;
    }
    function require_true_message_fail() external returns (uint256) {
        total = 10;
        require(vote(true), failText(2));
        return total;
    }
    function require_fail_message_fail() external pure returns (uint256) {
        require(fail(1) == 0, failText(2));
        return 0;
    }
    function revert_message_call() external returns (uint256) { total = 10; revert(text()); }
    function revert_message_fail() external pure returns (uint256) { revert(failText(1)); }
}
