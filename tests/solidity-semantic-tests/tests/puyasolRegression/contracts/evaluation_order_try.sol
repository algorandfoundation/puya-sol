// SPDX-License-Identifier: MIT
pragma solidity ^0.8.26;

error At(uint256 position);

contract EvaluationOrderPeer {
    uint256 public stored;

    function mix(uint256 a, uint256 b) external pure returns (uint256) { return a * 100 + b; }
    function mix3(uint256 a, uint256 b, uint256 c) external pure returns (uint256) { return a * 10000 + b * 100 + c; }
    function keep(uint256 a, uint256 b) external returns (uint256) { stored = a * 100 + b; return stored; }
    function both(uint256 a) external pure returns (uint256, uint256) { return (a, a + 1); }
}

contract EvaluationOrderChild {
    uint256 public value;

    constructor(uint256 a, uint256 b) { value = a * 100 + b; }
}

/// The operands of `try`: the arguments of the call, positional and named, the callee expression and the `gas`
/// option, and the arguments of `new C(...)`. Only the success path is compared (a failed inner call aborts the
/// transaction on the AVM): the calls succeed, or an operand fails before the call is made, which `catch` does not
/// see. `mix(a, b)` is `a * 100 + b`; `step` appends its digit to `trace`. Every function sets the state it reads.
/// Expected values: solc 0.8.38 on py-evm, one per pipeline (test_evaluation_order.py).
contract EvaluationOrderTry {
    EvaluationOrderPeer peer;
    uint256 total;
    uint256 zero;
    uint256 trace;

    function setPeer(EvaluationOrderPeer target) external { peer = target; }

    function burn() internal returns (uint256) { total -= 1; return total; }
    function fail(uint256 position) internal pure returns (uint256) { revert At(position); }
    function pick() internal returns (EvaluationOrderPeer) { total -= 1; return peer; }
    function failPeer(uint256 position) internal pure returns (EvaluationOrderPeer) { revert At(position); }
    function step(uint256 digit) internal returns (uint256) { trace = trace * 10 + digit; return digit; }
    function stepPeer(uint256 digit) internal returns (EvaluationOrderPeer) { trace = trace * 10 + digit; return peer; }

    function try_call_read() external returns (uint256) {
        total = 10;
        try peer.mix(burn(), total) returns (uint256 mixed) { return mixed; } catch { return 1; }
    }
    function try_read_call() external returns (uint256) {
        total = 10;
        try peer.mix(total, burn()) returns (uint256 mixed) { return mixed; } catch { return 1; }
    }
    function try_call_sub() external returns (uint256) {
        total = 10;
        try peer.mix(burn(), total - 1) returns (uint256 mixed) { return mixed; } catch { return 1; }
    }
    function try_sub_call() external returns (uint256) {
        total = 10;
        try peer.mix(total - 1, burn()) returns (uint256 mixed) { return mixed; } catch { return 1; }
    }
    function try_call_sub_call() external returns (uint256) {
        total = 10;
        try peer.mix3(burn(), total - 1, burn()) returns (uint256 mixed) { return mixed; } catch { return 1; }
    }
    function try_call_div() external returns (uint256) {
        total = 10;
        try peer.mix(burn(), total / 2) returns (uint256 mixed) { return mixed; } catch { return 1; }
    }
    function try_call_conditional() external returns (uint256) {
        total = 10;
        try peer.mix(burn(), total > 9 ? 1 : 2) returns (uint256 mixed) { return mixed; } catch { return 1; }
    }
    function try_named_call_sub() external returns (uint256) {
        total = 10;
        try peer.mix({b: burn(), a: total - 1}) returns (uint256 mixed) { return mixed; } catch { return 1; }
    }
    function try_named_sub_call() external returns (uint256) {
        total = 10;
        try peer.mix({b: total - 1, a: burn()}) returns (uint256 mixed) { return mixed; } catch { return 1; }
    }
    function try_callee_call_sub() external returns (uint256) {
        total = 10;
        try pick().mix(burn(), total - 1) returns (uint256 mixed) { return mixed; } catch { return 1; }
    }
    function try_callee_gas_arguments() external returns (uint256) {
        trace = 0;
        try stepPeer(1).mix{gas: 100000 + step(2)}(step(3), step(4)) returns (uint256) { return trace; } catch {
            return 1;
        }
    }
    function try_callee_named_arguments() external returns (uint256) {
        trace = 0;
        try stepPeer(1).mix({b: step(2), a: step(3)}) returns (uint256) { return trace; } catch { return 1; }
    }

    // The success block runs after the call, on the state the operands left.
    function try_results_and_read() external returns (uint256, uint256, uint256) {
        total = 10;
        try peer.both(burn()) returns (uint256 a, uint256 b) { return (a, b, total - 1); } catch { return (1, 1, 1); }
    }
    function try_write_then_getter() external returns (uint256, uint256) {
        total = 10;
        try peer.keep(burn(), total - 1) returns (uint256 kept) { return (kept, peer.stored()); } catch {
            return (1, 1);
        }
    }
    function try_result_plus_sub() external returns (uint256) {
        total = 10;
        try peer.mix(burn(), 1) returns (uint256 mixed) { return mixed + (total - 1); } catch { return 1; }
    }

    function try_new_call_sub() external returns (uint256) {
        total = 10;
        try new EvaluationOrderChild(burn(), total - 1) returns (EvaluationOrderChild child) {
            return child.value();
        } catch {
            return 1;
        }
    }
    function try_new_sub_call() external returns (uint256) {
        total = 10;
        try new EvaluationOrderChild(total - 1, burn()) returns (EvaluationOrderChild child) {
            return child.value();
        } catch {
            return 1;
        }
    }
    function try_new_named_call_sub() external returns (uint256) {
        total = 10;
        try new EvaluationOrderChild({b: burn(), a: total - 1}) returns (EvaluationOrderChild child) {
            return child.value();
        } catch {
            return 1;
        }
    }

    // An operand that fails before the call: `catch` does not run on either chain.
    function try_fail_fail() external returns (uint256) {
        try peer.mix(fail(1), fail(2)) returns (uint256 mixed) { return mixed; } catch { return 1; }
    }
    function try_fail_div() external returns (uint256) {
        total = 10;
        try peer.mix(fail(1), total / zero) returns (uint256 mixed) { return mixed; } catch { return 1; }
    }
    function try_div_fail() external returns (uint256) {
        total = 10;
        try peer.mix(total / zero, fail(2)) returns (uint256 mixed) { return mixed; } catch { return 1; }
    }
    function try_named_fail_fail() external returns (uint256) {
        try peer.mix({b: fail(2), a: fail(1)}) returns (uint256 mixed) { return mixed; } catch { return 1; }
    }
    function try_callee_fail_fail() external returns (uint256) {
        try failPeer(1).mix(fail(2), fail(3)) returns (uint256 mixed) { return mixed; } catch { return 1; }
    }
    function try_gas_fail_fail() external returns (uint256) {
        try peer.mix{gas: fail(1)}(fail(2), fail(3)) returns (uint256 mixed) { return mixed; } catch { return 1; }
    }
    function try_new_fail_fail() external returns (uint256) {
        try new EvaluationOrderChild(fail(1), fail(2)) returns (EvaluationOrderChild child) {
            return child.value();
        } catch {
            return 1;
        }
    }
    function try_new_fail_div() external returns (uint256) {
        total = 10;
        try new EvaluationOrderChild(fail(1), total / zero) returns (EvaluationOrderChild child) {
            return child.value();
        } catch {
            return 1;
        }
    }
}
