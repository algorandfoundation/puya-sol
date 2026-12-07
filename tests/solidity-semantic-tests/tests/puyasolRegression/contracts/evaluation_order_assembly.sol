// SPDX-License-Identifier: MIT
pragma solidity ^0.8.26;

/// Inline assembly: Yul evaluates the arguments of a built-in and of a function call from the last to the first.
/// `burn` writes `total` and returns it; `fail` reverts with its position as the 32 bytes of revert data.
/// Every function sets the state it reads.
/// Expected values: solc 0.8.38 on py-evm, one per pipeline (test_evaluation_order.py).
contract EvaluationOrderAssembly {
    uint256 total;
    uint256[4] slots;

    function yul_add_call_read() external returns (uint256 r) {
        total = 10;
        assembly {
            function burn() -> v { v := sub(sload(total.slot), 1) sstore(total.slot, v) }
            r := add(mul(burn(), 100), sload(total.slot))
        }
    }
    function yul_add_read_call() external returns (uint256 r) {
        total = 10;
        assembly {
            function burn() -> v { v := sub(sload(total.slot), 1) sstore(total.slot, v) }
            r := add(mul(sload(total.slot), 100), burn())
        }
    }
    function yul_sub_call_call() external returns (uint256 r) {
        total = 10;
        assembly {
            function burn() -> v { v := sub(sload(total.slot), 1) sstore(total.slot, v) }
            r := sub(mul(burn(), 100), burn())
        }
    }
    function yul_function_call_call() external returns (uint256 r) {
        total = 10;
        assembly {
            function burn() -> v { v := sub(sload(total.slot), 1) sstore(total.slot, v) }
            function mix(a, b) -> m { m := add(mul(a, 100), b) }
            r := mix(burn(), burn())
        }
    }
    function yul_addmod_calls() external returns (uint256 r) {
        total = 10;
        assembly {
            function burn() -> v { v := sub(sload(total.slot), 1) sstore(total.slot, v) }
            r := addmod(burn(), burn(), burn())
        }
    }
    function yul_sstore_key_value() external returns (uint256, uint256, uint256) {
        total = 10;
        delete slots;
        assembly {
            function burn() -> v { v := sub(sload(total.slot), 1) sstore(total.slot, v) }
            sstore(add(slots.slot, sub(burn(), 8)), burn())
        }
        return (slots[0], slots[1], total);
    }
    function yul_fail_fail() external pure returns (uint256 r) {
        assembly {
            function fail(position) -> v { mstore(0, position) revert(0, 32) }
            r := add(fail(1), fail(2))
        }
    }
    function yul_function_fail_fail() external pure returns (uint256 r) {
        assembly {
            function fail(position) -> v { mstore(0, position) revert(0, 32) }
            function mix(a, b) -> m { m := add(mul(a, 100), b) }
            r := mix(fail(1), fail(2))
        }
    }
}
