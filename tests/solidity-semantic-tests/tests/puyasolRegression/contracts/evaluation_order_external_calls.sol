// SPDX-License-Identifier: MIT
pragma solidity ^0.8.26;

error At(uint256 position);

contract EvaluationOrderPeer {
    uint256 public stored;

    function mix(uint256 a, uint256 b) external pure returns (uint256) { return a * 100 + b; }
    function mix3(uint256 a, uint256 b, uint256 c) external pure returns (uint256) { return a * 10000 + b * 100 + c; }
    function keep(uint256 a, uint256 b) external returns (uint256) { stored = a * 100 + b; return stored; }
    function both(uint256 a) external pure returns (uint256, uint256) { return (a, a + 1); }
    function measure(bytes calldata data, bytes1 last) external pure returns (uint256) {
        return data.length * 100 + uint8(last);
    }
}

contract EvaluationOrderChild {
    uint256 public value;

    constructor(uint256 a, uint256 b) { value = a * 100 + b; }
}

/// The arguments of calls that leave the contract: a call to a second contract with positional and with named
/// arguments, with the callee and the `gas` option as further operands, a call's result beside other operands,
/// and `new C(...)`. `mix(a, b)` is `a * 100 + b`; `step` appends its digit to `trace`.
/// Every function sets the state it reads.
/// Expected values: solc 0.8.38 on py-evm, one per pipeline (test_evaluation_order.py).
contract EvaluationOrderExternalCalls {
    EvaluationOrderPeer peer;
    uint256 total;
    uint256 zero;
    uint256 trace;
    uint256 cursor;
    uint256[4] slots;
    bytes raw;
    uint8 small;

    function setPeer(EvaluationOrderPeer target) external { peer = target; }

    function burn() internal returns (uint256) { total -= 1; return total; }
    function bump() internal returns (uint8) { small += 1; return small; }
    function fail(uint256 position) internal pure returns (uint256) { revert At(position); }
    function next() internal returns (uint256) { return cursor++; }
    function extend() internal returns (bytes1) { raw.push(0x37); return 0x38; }
    function pick() internal returns (EvaluationOrderPeer) { total -= 1; return peer; }
    function step(uint256 digit) internal returns (uint256) { trace = trace * 10 + digit; return digit; }
    function stepPeer(uint256 digit) internal returns (EvaluationOrderPeer) { trace = trace * 10 + digit; return peer; }

    function external_call_read() external returns (uint256) { total = 10; return peer.mix(burn(), total); }
    function external_read_call() external returns (uint256) { total = 10; return peer.mix(total, burn()); }
    function external_call_sub() external returns (uint256) { total = 10; return peer.mix(burn(), total - 1); }
    function external_sub_call() external returns (uint256) { total = 10; return peer.mix(total - 1, burn()); }
    function external_call_sub_call() external returns (uint256) {
        total = 10;
        return peer.mix3(burn(), total - 1, burn());
    }
    function external_call_div() external returns (uint256) { total = 10; return peer.mix(burn(), total / 2); }
    function external_call_narrow() external returns (uint256) { small = 5; return peer.mix(bump(), small + 1); }
    function external_call_conditional() external returns (uint256) {
        total = 10;
        return peer.mix(burn(), total > 9 ? 1 : 2);
    }
    function external_nested() external returns (uint256) {
        total = 10;
        return peer.mix(peer.mix(burn(), total - 1), burn());
    }
    function external_fail_fail() external view returns (uint256) { return peer.mix(fail(1), fail(2)); }
    function external_fail_div() external returns (uint256) { total = 10; return peer.mix(fail(1), total / zero); }
    function external_div_fail() external returns (uint256) { total = 10; return peer.mix(total / zero, fail(2)); }
    function external_named_call_sub() external returns (uint256) {
        total = 10;
        return peer.mix({b: burn(), a: total - 1});
    }
    function external_named_sub_call() external returns (uint256) {
        total = 10;
        return peer.mix({b: total - 1, a: burn()});
    }
    function external_named_fail_fail() external view returns (uint256) { return peer.mix({b: fail(2), a: fail(1)}); }

    // The callee and the call options are operands too.
    function external_callee_call_sub() external returns (uint256) { total = 10; return pick().mix(burn(), total - 1); }
    function external_callee_fail() external returns (uint256) { total = 10; return pick().mix(fail(1), total / zero); }
    function external_callee_gas_arguments() external returns (uint256) {
        trace = 0;
        stepPeer(1).mix{gas: 100000 + step(2)}(step(3), step(4));
        return trace;
    }
    function external_callee_named_arguments() external returns (uint256) {
        trace = 0;
        stepPeer(1).mix({b: step(2), a: step(3)});
        return trace;
    }

    // A call's result beside other operands.
    function external_result_tuple() external returns (uint256, uint256) {
        total = 10;
        return (peer.mix(burn(), 1), total - 1);
    }
    function external_result_plus_sub() external returns (uint256) {
        total = 10;
        return peer.mix(burn(), 1) + (total - 1);
    }
    function external_results_declared() external returns (uint256, uint256, uint256) {
        total = 10;
        (uint256 a, uint256 b) = peer.both(burn());
        return (a, b, total - 1);
    }
    function external_results_assigned() external returns (uint256, uint256, uint256, uint256) {
        total = 10;
        cursor = 0;
        delete slots;
        (slots[next()], slots[next()]) = peer.both(next() + 5);
        return (slots[0], slots[1], slots[2], cursor);
    }
    function external_storage_bytes_writer() external returns (uint256) {
        raw = "ab";
        return peer.measure(raw, extend());
    }
    function external_write_then_getter() external returns (uint256, uint256) {
        total = 10;
        return (peer.keep(burn(), total - 1), peer.stored());
    }
    function external_getter_then_write() external returns (uint256, uint256) {
        total = 10;
        peer.keep(0, 7);
        return (peer.stored(), peer.keep(burn(), total - 1));
    }

    function new_contract_read_call() external returns (uint256) {
        total = 10;
        return new EvaluationOrderChild(total, burn()).value();
    }
    function new_contract_call_sub() external returns (uint256) {
        total = 10;
        return new EvaluationOrderChild(burn(), total - 1).value();
    }
    function new_contract_sub_call() external returns (uint256) {
        total = 10;
        return new EvaluationOrderChild(total - 1, burn()).value();
    }
    function new_contract_named_call_sub() external returns (uint256) {
        total = 10;
        return new EvaluationOrderChild({b: burn(), a: total - 1}).value();
    }
    function new_contract_fail_fail() external returns (uint256) {
        return new EvaluationOrderChild(fail(1), fail(2)).value();
    }
    function new_contract_fail_div() external returns (uint256) {
        total = 10;
        return new EvaluationOrderChild(fail(1), total / zero).value();
    }
}
