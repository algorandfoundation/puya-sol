// SPDX-License-Identifier: MIT
pragma solidity ^0.8.24;

/// A contract that called the Uniswap V2 system on mainnet (a bot, an aggregator, a vault), in the replay (same code
/// on both legs). It makes the calls the contract made, in their mainnet order: the system calls and the token
/// transfers into pairs (the V2 pattern: pay the pair, then swap / mint), and, inside the flash-swap callbacks a
/// pair makes into it (uniswapV2Call), the calls the contract made there (the next pair, the repayment), to any
/// depth. Nothing is paid that mainnet did not pay: a repayment is one of the calls.
contract ReplayRouter {
    struct Action {
        int256 parent;        // index of the action whose callback makes this call; -1: a top-level call
        address target;
        bytes data;
    }

    Action[] internal actions;
    uint256 internal cursor;             // the next action to make
    int256 internal current = -1;        // the action being made (a callback it receives makes its children)

    /// the calls of one root, in pre-order (the trace order); returns what call `main` (the root itself) returned
    function run(Action[] calldata calls, uint256 main) external returns (bytes memory result) {
        for (uint256 i = 0; i < calls.length; i++) {
            actions.push(calls[i]);
        }
        cursor = 0;
        while (cursor < actions.length) {
            uint256 k = cursor;
            bytes memory r = _make(k);
            if (k == main) {
                result = r;
            }
        }
        delete actions;
        current = -1;
    }

    function _make(uint256 k) internal returns (bytes memory) {
        Action memory a = actions[k];
        int256 outer = current;
        current = int256(k);
        cursor = k + 1;
        (bool ok, bytes memory result) = a.target.call(a.data);
        if (!ok) {
            assembly {
                revert(add(result, 32), mload(result))
            }
        }
        current = outer;
        return result;
    }

    /// a pair's flash swap: the calls the current action's callback made (its children)
    function uniswapV2Call(address, uint256, uint256, bytes calldata) external {
        int256 me = current;
        while (cursor < actions.length && actions[cursor].parent == me) {
            _make(cursor);
        }
    }
}
