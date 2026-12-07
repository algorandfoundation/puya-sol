// SPDX-License-Identifier: MIT
pragma solidity ^0.8.26;

error At(uint256 position);

/// The code `delegatecall` runs. Its state variables are the caller's, slot by slot: delegated code reads and
/// writes the caller's storage.
contract EvaluationOrderPeer {
    address owner;
    uint256 total;
    uint256 zero;
    uint256 trace;
    uint256 stored;

    function mix(uint256 a, uint256 b) external pure returns (uint256) { return a * 100 + b; }
    function mix3(uint256 a, uint256 b, uint256 c) external pure returns (uint256) { return a * 10000 + b * 100 + c; }
    function keep(uint256 a, uint256 b) external returns (uint256) { stored = a * 100 + b + total; return stored; }
}

/// The operands of `delegatecall`: the target expression, the `gas` option and the operands of the data, an
/// encoder written in place that names the callee's declaration. Only outcomes that are the same on both chains: the
/// delegated calls succeed, or an operand fails before the call is made. `mix(a, b)` is `a * 100 + b`; `step`
/// appends its digit to `trace`. Every function sets the state it reads.
/// Expected values: solc 0.8.38 on py-evm, one per pipeline (test_evaluation_order.py).
contract EvaluationOrderDelegatecall {
    EvaluationOrderPeer peer;
    uint256 total;
    uint256 zero;
    uint256 trace;
    uint256 stored;

    function setPeer(EvaluationOrderPeer target) external { peer = target; }

    function burn() internal returns (uint256) { total -= 1; return total; }
    function fail(uint256 position) internal pure returns (uint256) { revert At(position); }
    function pickTarget() internal returns (address) { total -= 1; return address(peer); }
    function failTarget(uint256 position) internal pure returns (address) { revert At(position); }
    function step(uint256 digit) internal returns (uint256) { trace = trace * 10 + digit; return digit; }
    function stepTarget(uint256 digit) internal returns (address) { trace = trace * 10 + digit; return address(peer); }
    function mixed(bool ok, bytes memory out) internal pure returns (uint256) {
        require(ok);
        return abi.decode(out, (uint256));
    }

    function delegatecall_target_call_sub() external returns (uint256) {
        total = 10;
        (bool ok, bytes memory out) =
            pickTarget().delegatecall(abi.encodeCall(EvaluationOrderPeer.mix, (burn(), total - 1)));
        return mixed(ok, out);
    }
    function delegatecall_sub_call() external returns (uint256) {
        total = 10;
        (bool ok, bytes memory out) =
            address(peer).delegatecall(abi.encodeCall(EvaluationOrderPeer.mix, (total - 1, burn())));
        return mixed(ok, out);
    }
    function delegatecall_selector_call_sub() external returns (uint256) {
        total = 10;
        (bool ok, bytes memory out) =
            pickTarget().delegatecall(abi.encodeWithSelector(EvaluationOrderPeer.mix.selector, burn(), total - 1));
        return mixed(ok, out);
    }
    function delegatecall_target_arguments() external returns (uint256) {
        trace = 0;
        (bool ok,) =
            stepTarget(1).delegatecall(abi.encodeCall(EvaluationOrderPeer.mix3, (step(2), step(3), step(4))));
        require(ok);
        return trace;
    }
    function delegatecall_gas_arguments() external returns (uint256) {
        trace = 0;
        (bool ok,) = stepTarget(1).delegatecall{gas: 100000 + step(2)}(
            abi.encodeCall(EvaluationOrderPeer.mix, (step(3), step(4))));
        require(ok);
        return trace;
    }
    // The delegated code reads `total` after every operand ran, and writes `stored` of the caller.
    function delegatecall_keep_reads_state() external returns (uint256, uint256, uint256) {
        total = 10;
        stored = 0;
        (bool ok, bytes memory out) =
            pickTarget().delegatecall(abi.encodeCall(EvaluationOrderPeer.keep, (burn(), total - 1)));
        return (mixed(ok, out), stored, total);
    }
    function delegatecall_fail_fail() external returns (uint256) {
        (bool ok, bytes memory out) =
            failTarget(1).delegatecall(abi.encodeCall(EvaluationOrderPeer.mix, (fail(2), fail(3))));
        return mixed(ok, out);
    }
    function delegatecall_data_fail() external returns (uint256) {
        total = 10;
        (bool ok, bytes memory out) =
            address(peer).delegatecall(abi.encodeCall(EvaluationOrderPeer.mix, (fail(2), total / zero)));
        return mixed(ok, out);
    }
    function delegatecall_gas_fail_fail() external returns (uint256) {
        (bool ok, bytes memory out) =
            address(peer).delegatecall{gas: fail(1)}(abi.encodeCall(EvaluationOrderPeer.mix, (fail(2), 0)));
        return mixed(ok, out);
    }
}
