// SPDX-License-Identifier: MIT
pragma solidity ^0.8.26;

error At(uint256 position);

contract EvaluationOrderPeer {
    function take(uint256 a) external payable returns (uint256) { return msg.value * 100 + a; }
    function take2(uint256 a, uint256 b) external payable returns (uint256) {
        return msg.value * 10000 + a * 100 + b;
    }
    // Empty: `transfer` and `send` forward 2,300 gas on the EVM, too little to write storage.
    receive() external payable {}
}

contract EvaluationOrderChild {
    uint256 public value;

    constructor(uint256 a) payable { value = msg.value * 100 + a; }
}

/// The `value` option beside the other operands of a call: the callee, the `gas` option in either order, the
/// arguments; `new C{value: ...}(...)`; the target and amount of `transfer` and `send`, and of `call{value: ...}`.
/// Values are a few units of the chain's currency (wei, microAlgos), paid from the contract's balance; a peer's
/// balance is read only as the difference a payment made. `take(a)` is
/// `msg.value * 100 + a`; `step` appends its digit to `trace`. Every function sets the state it reads.
/// Expected values: solc 0.8.38 on py-evm, one per pipeline (test_evaluation_order.py).
contract EvaluationOrderValue {
    EvaluationOrderPeer peer;
    uint256 total;
    uint256 zero;
    uint256 trace;

    receive() external payable {}

    function setPeer(EvaluationOrderPeer target) external { peer = target; }

    function burn() internal returns (uint256) { total -= 1; return total; }
    function fail(uint256 position) internal pure returns (uint256) { revert At(position); }
    function pick() internal returns (EvaluationOrderPeer) { total -= 1; return peer; }
    function step(uint256 digit) internal returns (uint256) { trace = trace * 10 + digit; return digit; }
    function stepPeer(uint256 digit) internal returns (EvaluationOrderPeer) { trace = trace * 10 + digit; return peer; }
    function stepPayee(uint256 digit) internal returns (address payable) {
        trace = trace * 10 + digit;
        return payable(address(peer));
    }
    function failPeer(uint256 position) internal pure returns (EvaluationOrderPeer) { revert At(position); }
    function pickPayee() internal returns (address payable) { total -= 1; return payable(address(peer)); }
    function failPayee(uint256 position) internal pure returns (address payable) { revert At(position); }

    function value_call_sub() external returns (uint256) { total = 10; return peer.take{value: burn()}(total - 1); }
    function value_sub_call() external returns (uint256) { total = 10; return peer.take{value: total - 1}(burn()); }
    function value_read_call() external returns (uint256) { total = 10; return peer.take{value: total}(burn()); }
    function value_callee_call_sub() external returns (uint256) {
        total = 10;
        return pick().take{value: burn()}(total - 1);
    }
    function value_callee_arguments() external returns (uint256) {
        trace = 0;
        stepPeer(1).take2{value: step(2)}(step(3), step(4));
        return trace;
    }
    function value_gas_arguments() external returns (uint256) {
        trace = 0;
        stepPeer(1).take2{value: step(2), gas: 100000 + step(3)}(step(4), step(5));
        return trace;
    }
    function gas_value_arguments() external returns (uint256) {
        trace = 0;
        stepPeer(1).take2{gas: 100000 + step(2), value: step(3)}(step(4), step(5));
        return trace;
    }
    function value_named_arguments() external returns (uint256) {
        trace = 0;
        stepPeer(1).take2{value: step(2)}({b: step(3), a: step(4)});
        return trace;
    }
    function value_fail_fail() external returns (uint256) { return peer.take{value: fail(1)}(fail(2)); }
    function value_fail_div() external returns (uint256) { total = 10; return peer.take{value: fail(1)}(total / zero); }
    function value_div_fail() external returns (uint256) { total = 10; return peer.take{value: total / zero}(fail(2)); }
    function value_callee_fail_fail() external returns (uint256) {
        return failPeer(1).take{value: fail(2)}(fail(3));
    }
    function value_gas_fail_fail() external returns (uint256) {
        return peer.take{gas: fail(1), value: fail(2)}(fail(3));
    }
    function gas_value_fail_fail() external returns (uint256) {
        return peer.take{value: fail(1), gas: fail(2)}(fail(3));
    }

    function new_value_call_sub() external returns (uint256) {
        total = 10;
        return new EvaluationOrderChild{value: burn()}(total - 1).value();
    }
    function new_value_sub_call() external returns (uint256) {
        total = 10;
        return new EvaluationOrderChild{value: total - 1}(burn()).value();
    }
    function new_value_arguments() external returns (uint256) {
        trace = 0;
        new EvaluationOrderChild{value: step(1)}(step(2));
        return trace;
    }
    function new_value_fail_fail() external returns (uint256) {
        return new EvaluationOrderChild{value: fail(1)}(fail(2)).value();
    }

    function transfer_payee_amount() external returns (uint256) {
        trace = 0;
        stepPayee(1).transfer(step(2));
        return trace;
    }
    // The amount paid: 1 when the payee ran first.
    function transfer_payee_sub() external returns (uint256) {
        total = 10;
        uint256 before = address(peer).balance;
        pickPayee().transfer(total - 8);
        return address(peer).balance - before;
    }
    function send_payee_amount() external returns (uint256) {
        trace = 0;
        require(stepPayee(1).send(step(2)));
        return trace;
    }
    function send_payee_sub() external returns (uint256) {
        total = 10;
        uint256 before = address(peer).balance;
        require(pickPayee().send(total - 8));
        return address(peer).balance - before;
    }
    function transfer_fail_fail() external returns (uint256) {
        failPayee(1).transfer(fail(2));
        return 0;
    }
    function send_fail_fail() external returns (uint256) {
        return failPayee(1).send(fail(2)) ? 1 : 0;
    }
    function call_value_arguments() external returns (uint256) {
        trace = 0;
        (bool ok, bytes memory out) =
            stepPayee(1).call{value: step(2)}(abi.encodeCall(EvaluationOrderPeer.take2, (step(3), step(4))));
        require(ok);
        return abi.decode(out, (uint256)) * 10000 + trace;
    }
    function call_gas_value_arguments() external returns (uint256) {
        trace = 0;
        (bool ok, bytes memory out) = stepPayee(1).call{gas: 100000 + step(2), value: step(3)}(
            abi.encodeCall(EvaluationOrderPeer.take2, (step(4), step(5))));
        require(ok);
        return abi.decode(out, (uint256)) * 100000 + trace;
    }
    function call_value_fail_fail() external returns (uint256) {
        (bool ok,) = failPayee(1).call{value: fail(2)}(abi.encodeCall(EvaluationOrderPeer.take, (fail(3))));
        return ok ? 1 : 0;
    }
}
