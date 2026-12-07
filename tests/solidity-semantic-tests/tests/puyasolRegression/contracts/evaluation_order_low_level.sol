// SPDX-License-Identifier: MIT
pragma solidity ^0.8.26;

error At(uint256 position);

contract EvaluationOrderPeer {
    uint256 public stored;

    function mix(uint256 a, uint256 b) external pure returns (uint256) { return a * 100 + b; }
    function mix3(uint256 a, uint256 b, uint256 c) external pure returns (uint256) { return a * 10000 + b * 100 + c; }
    function keep(uint256 a, uint256 b) external returns (uint256) { stored = a * 100 + b; return stored; }
}

/// The operands of low-level calls: the target expression, the `gas` option and the operands of the data of `call` and
/// `staticcall`. The data is the encoder written in place and names the callee's declaration (`abi.encodeCall`,
/// `abi.encodeWithSelector(P.f.selector, ...)`), so the call is the same method call in both ABI profiles. Only
/// outcomes that are the same on both chains: the inner calls succeed, or an operand fails before the call is made.
/// `mix(a, b)` is `a * 100 + b`; `step` appends its digit to `trace`. Every function sets the state it reads.
/// Expected values: solc 0.8.38 on py-evm, one per pipeline (test_evaluation_order.py).
contract EvaluationOrderLowLevel {
    EvaluationOrderPeer peer;
    uint256 total;
    uint256 zero;
    uint256 trace;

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

    function call_target_call_sub() external returns (uint256) {
        total = 10;
        (bool ok, bytes memory out) = pickTarget().call(abi.encodeCall(EvaluationOrderPeer.mix, (burn(), total - 1)));
        return mixed(ok, out);
    }
    function call_read_call() external returns (uint256) {
        total = 10;
        (bool ok, bytes memory out) = address(peer).call(abi.encodeCall(EvaluationOrderPeer.mix, (total, burn())));
        return mixed(ok, out);
    }
    function call_selector_call_sub() external returns (uint256) {
        total = 10;
        (bool ok, bytes memory out) =
            pickTarget().call(abi.encodeWithSelector(EvaluationOrderPeer.mix.selector, burn(), total - 1));
        return mixed(ok, out);
    }
    function call_target_arguments() external returns (uint256) {
        trace = 0;
        (bool ok,) = stepTarget(1).call(abi.encodeCall(EvaluationOrderPeer.mix3, (step(2), step(3), step(4))));
        require(ok);
        return trace;
    }
    function call_gas_arguments() external returns (uint256) {
        trace = 0;
        (bool ok,) = stepTarget(1).call{gas: 100000 + step(2)}(
            abi.encodeCall(EvaluationOrderPeer.mix, (step(3), step(4))));
        require(ok);
        return trace;
    }
    function call_write_then_getter() external returns (uint256, uint256) {
        total = 10;
        (bool ok, bytes memory out) = pickTarget().call(abi.encodeCall(EvaluationOrderPeer.keep, (burn(), total - 1)));
        return (mixed(ok, out), peer.stored());
    }
    function call_result_plus_sub() external returns (uint256) {
        total = 10;
        (bool ok, bytes memory out) = address(peer).call(abi.encodeCall(EvaluationOrderPeer.mix, (burn(), 1)));
        return mixed(ok, out) + (total - 1);
    }
    function call_fail_fail() external returns (uint256) {
        (bool ok, bytes memory out) = failTarget(1).call(abi.encodeCall(EvaluationOrderPeer.mix, (fail(2), fail(3))));
        return mixed(ok, out);
    }
    function call_target_fail() external returns (uint256) {
        total = 10;
        (bool ok, bytes memory out) = failTarget(1).call(abi.encodeCall(EvaluationOrderPeer.mix, (total / zero, 0)));
        return mixed(ok, out);
    }
    function call_data_fail() external returns (uint256) {
        total = 10;
        (bool ok, bytes memory out) =
            address(peer).call(abi.encodeCall(EvaluationOrderPeer.mix, (fail(2), total / zero)));
        return mixed(ok, out);
    }
    function call_gas_fail_fail() external returns (uint256) {
        (bool ok, bytes memory out) =
            address(peer).call{gas: fail(1)}(abi.encodeCall(EvaluationOrderPeer.mix, (fail(2), fail(3))));
        return mixed(ok, out);
    }
    function call_target_gas_fail() external returns (uint256) {
        total = 10;
        (bool ok, bytes memory out) =
            failTarget(1).call{gas: total / zero}(abi.encodeCall(EvaluationOrderPeer.mix, (0, 0)));
        return mixed(ok, out);
    }

    function staticcall_target_call_sub() external returns (uint256) {
        total = 10;
        (bool ok, bytes memory out) =
            pickTarget().staticcall(abi.encodeCall(EvaluationOrderPeer.mix, (burn(), total - 1)));
        return mixed(ok, out);
    }
    function staticcall_sub_call() external returns (uint256) {
        total = 10;
        (bool ok, bytes memory out) =
            address(peer).staticcall(abi.encodeCall(EvaluationOrderPeer.mix, (total - 1, burn())));
        return mixed(ok, out);
    }
    function staticcall_target_arguments() external returns (uint256) {
        trace = 0;
        (bool ok,) = stepTarget(1).staticcall(abi.encodeCall(EvaluationOrderPeer.mix3, (step(2), step(3), step(4))));
        require(ok);
        return trace;
    }
    function staticcall_gas_arguments() external returns (uint256) {
        trace = 0;
        (bool ok,) = stepTarget(1).staticcall{gas: 100000 + step(2)}(
            abi.encodeCall(EvaluationOrderPeer.mix, (step(3), step(4))));
        require(ok);
        return trace;
    }
    function staticcall_fail_fail() external returns (uint256) {
        (bool ok, bytes memory out) =
            failTarget(1).staticcall(abi.encodeCall(EvaluationOrderPeer.mix, (fail(2), fail(3))));
        return mixed(ok, out);
    }
    function staticcall_data_fail() external returns (uint256) {
        total = 10;
        (bool ok, bytes memory out) =
            address(peer).staticcall(abi.encodeCall(EvaluationOrderPeer.mix, (total / zero, fail(3))));
        return mixed(ok, out);
    }
}
