// SPDX-License-Identifier: MIT
pragma solidity ^0.8.26;

error At(uint256 position);

contract EvaluationOrderPeer {
    function mix(uint256 a, uint256 b) external pure returns (uint256) { return a * 100 + b; }
    function swap(uint256 a, uint256 b) external pure returns (uint256) { return b * 100 + a; }
}

/// The operands of a call of the contract to itself (`this.f(...)`) and of a call through an external function pointer
/// (`pointer(...)`): the arguments, positional and named, the `gas` option and the callee expression (a pointer an
/// expression returns, a pointer in storage beside an argument that replaces it). Pointers name functions of this
/// contract and of a second one. A call through a contract value that holds `this` (`self().f()`) is no self-call the
/// compiler sees and aborts on the AVM, so the callee expression of a self-call is a pointer here. `mix(a, b)` is `a *
/// 100 + b`, `swap(a, b)` `b * 100 + a`; `step` appends its digit to `trace`. Every function sets the state it reads.
/// Expected values: solc 0.8.38 on py-evm, one per pipeline (test_evaluation_order.py).
contract EvaluationOrderSelfCalls {
    EvaluationOrderPeer peer;
    uint256 total;
    uint256 zero;
    uint256 trace;
    uint256 stored;
    function(uint256, uint256) external returns (uint256) held;

    function setPeer(EvaluationOrderPeer target) external { peer = target; }

    function mix(uint256 a, uint256 b) external pure returns (uint256) { return a * 100 + b; }
    function swap(uint256 a, uint256 b) external pure returns (uint256) { return b * 100 + a; }
    function mix3(uint256 a, uint256 b, uint256 c) external pure returns (uint256) { return a * 10000 + b * 100 + c; }
    function keep(uint256 a, uint256 b) external returns (uint256) { stored = a * 100 + b; return stored; }
    function withTotal(uint256 a) external view returns (uint256) { return a * 100 + total; }

    function burn() internal returns (uint256) { total -= 1; return total; }
    function fail(uint256 position) internal pure returns (uint256) { revert At(position); }
    function step(uint256 digit) internal returns (uint256) { trace = trace * 10 + digit; return digit; }
    function pointer() internal returns (function(uint256, uint256) external returns (uint256)) {
        total -= 1;
        return this.mix;
    }
    function stepPointer(uint256 digit) internal returns (function(uint256, uint256) external returns (uint256)) {
        trace = trace * 10 + digit;
        return this.mix;
    }
    function failPointer(uint256 position)
        internal pure returns (function(uint256, uint256) external returns (uint256))
    {
        revert At(position);
    }
    function peerPointer() internal returns (function(uint256, uint256) external returns (uint256)) {
        total -= 1;
        return peer.mix;
    }
    function replace() internal returns (uint256) { held = this.swap; total -= 1; return total; }
    function replaceWithPeer() internal returns (uint256) { held = peer.swap; total -= 1; return total; }

    function this_call_read() external returns (uint256) { total = 10; return this.mix(burn(), total); }
    function this_read_call() external returns (uint256) { total = 10; return this.mix(total, burn()); }
    function this_call_sub() external returns (uint256) { total = 10; return this.mix(burn(), total - 1); }
    function this_sub_call() external returns (uint256) { total = 10; return this.mix(total - 1, burn()); }
    function this_call_sub_call() external returns (uint256) {
        total = 10;
        return this.mix3(burn(), total - 1, burn());
    }
    function this_call_div() external returns (uint256) { total = 10; return this.mix(burn(), total / 2); }
    function this_named_call_sub() external returns (uint256) {
        total = 10;
        return this.mix({b: burn(), a: total - 1});
    }
    function this_named_sub_call() external returns (uint256) {
        total = 10;
        return this.mix({b: total - 1, a: burn()});
    }
    function this_gas_arguments() external returns (uint256) {
        trace = 0;
        this.mix{gas: 100000 + step(1)}(step(2), step(3));
        return trace;
    }
    function this_named_arguments() external returns (uint256) {
        trace = 0;
        this.mix({b: step(1), a: step(2)});
        return trace;
    }
    // The copy runs on the contract's state as the arguments left it; the caller reads what the copy wrote.
    function this_callee_reads_state() external returns (uint256) { total = 10; return this.withTotal(burn()); }
    function this_write_then_read() external returns (uint256, uint256) {
        total = 10;
        stored = 0;
        return (this.keep(burn(), total - 1), stored);
    }
    function this_result_plus_sub() external returns (uint256) { total = 10; return this.mix(burn(), 1) + (total - 1); }
    function this_fail_fail() external returns (uint256) { return this.mix(fail(1), fail(2)); }
    function this_fail_div() external returns (uint256) { total = 10; return this.mix(fail(1), total / zero); }
    function this_div_fail() external returns (uint256) { total = 10; return this.mix(total / zero, fail(2)); }
    function this_named_fail_fail() external returns (uint256) { return this.mix({b: fail(2), a: fail(1)}); }
    function this_gas_fail_fail() external returns (uint256) { return this.mix{gas: fail(1)}(fail(2), fail(3)); }

    function pointer_local_call_sub() external returns (uint256) {
        total = 10;
        function(uint256, uint256) external returns (uint256) local = this.mix;
        return local(burn(), total - 1);
    }
    function pointer_local_sub_call() external returns (uint256) {
        total = 10;
        function(uint256, uint256) external returns (uint256) local = this.mix;
        return local(total - 1, burn());
    }
    function pointer_expression_call_sub() external returns (uint256) {
        total = 10;
        return pointer()(burn(), total - 1);
    }
    function pointer_expression_sub_call() external returns (uint256) {
        total = 10;
        return pointer()(total - 1, burn());
    }
    function pointer_expression_arguments() external returns (uint256) {
        trace = 0;
        stepPointer(1)(step(2), step(3));
        return trace;
    }
    function pointer_expression_gas_arguments() external returns (uint256) {
        trace = 0;
        stepPointer(1){gas: 100000 + step(2)}(step(3), step(4));
        return trace;
    }
    function pointer_peer_call_sub() external returns (uint256) { total = 10; return peerPointer()(burn(), total - 1); }
    function pointer_peer_local_sub_call() external returns (uint256) {
        total = 10;
        function(uint256, uint256) external returns (uint256) local = peer.mix;
        return local(total - 1, burn());
    }
    // The pointer is a storage read; an argument replaces it.
    function pointer_storage_replaced() external returns (uint256) {
        total = 10;
        held = this.mix;
        return held(replace(), 1);
    }
    function pointer_storage_replaced_by_peer() external returns (uint256) {
        total = 10;
        held = this.mix;
        return held(1, replaceWithPeer());
    }
    function pointer_fail_fail() external returns (uint256) {
        function(uint256, uint256) external returns (uint256) local = this.mix;
        return local(fail(1), fail(2));
    }
    function pointer_expression_fail_fail() external returns (uint256) { return failPointer(1)(fail(2), fail(3)); }
    function pointer_expression_div_fail() external returns (uint256) {
        total = 10;
        return pointer()(total / zero, fail(3));
    }
    function pointer_gas_fail_fail() external returns (uint256) {
        function(uint256, uint256) external returns (uint256) local = this.mix;
        return local{gas: fail(1)}(fail(2), fail(3));
    }
}
