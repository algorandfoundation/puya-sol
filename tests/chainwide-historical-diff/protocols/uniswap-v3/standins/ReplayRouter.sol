// SPDX-License-Identifier: MIT
pragma solidity ^0.8.24;

interface IReplayToken {
    function transfer(address to, uint256 amount) external returns (bool);
}

/// A contract that called the Uniswap V3 system on mainnet (a bot, a vault, an aggregator), in the replay (same
/// code on both legs). It makes the system calls the contract made, in their mainnet order: the root and, inside
/// the callbacks a pool makes into it (swap / mint / flash), the calls the contract made there (an arbitrage's next
/// pool, ...), to any depth. Each callback pays the pool what it asks, from the router's own stand-in tokens.
contract ReplayRouter {
    struct Action {
        int256 parent;        // index of the action whose callback makes this call; -1: a top-level call
        address target;
        bytes data;
    }

    struct Pool {
        address pool;
        address token0;
        address token1;
    }

    bytes4 private constant FLASH = bytes4(keccak256("flash(address,uint256,uint256,bytes)"));

    Action[] internal actions;
    uint256 internal cursor;             // the next action to make
    int256 internal current = -1;        // the action being made (a callback it receives makes its children)
    mapping(address => address[2]) public poolTokens;
    mapping(address => uint256[2]) internal flashAmounts;

    /// the calls of one root, in pre-order (the trace order); returns what the first top-level call returned
    function run(Action[] calldata calls, Pool[] calldata pools) external returns (bytes memory result) {
        for (uint256 i = 0; i < pools.length; i++) {
            poolTokens[pools[i].pool] = [pools[i].token0, pools[i].token1];
        }
        for (uint256 i = 0; i < calls.length; i++) {
            actions.push(calls[i]);
        }
        cursor = 0;
        bool first = true;
        while (cursor < actions.length) {
            bytes memory r = _make(cursor);
            if (first) {
                result = r;
                first = false;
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
        if (bytes4(a.data) == FLASH) {
            (, uint256 amount0, uint256 amount1) = abi.decode(_args(a.data), (address, uint256, uint256));
            flashAmounts[a.target] = [amount0, amount1];
        }
        (bool ok, bytes memory result) = a.target.call(a.data);
        if (!ok) {
            assembly {
                revert(add(result, 32), mload(result))
            }
        }
        current = outer;
        return result;
    }

    function _args(bytes memory data) internal pure returns (bytes memory out) {
        out = new bytes(data.length - 4);
        for (uint256 i = 0; i < out.length; i++) {
            out[i] = data[i + 4];
        }
    }

    /// the calls the current action's callback makes (its children), then the payment
    function _callback(uint256 owed0, uint256 owed1) internal {
        int256 me = current;
        while (cursor < actions.length && actions[cursor].parent == me) {
            _make(cursor);
        }
        address[2] memory t = poolTokens[msg.sender];
        if (owed0 > 0) IReplayToken(t[0]).transfer(msg.sender, owed0);
        if (owed1 > 0) IReplayToken(t[1]).transfer(msg.sender, owed1);
    }

    function uniswapV3SwapCallback(int256 amount0Delta, int256 amount1Delta, bytes calldata) external {
        _callback(amount0Delta > 0 ? uint256(amount0Delta) : 0, amount1Delta > 0 ? uint256(amount1Delta) : 0);
    }

    function uniswapV3MintCallback(uint256 amount0Owed, uint256 amount1Owed, bytes calldata) external {
        _callback(amount0Owed, amount1Owed);
    }

    function uniswapV3FlashCallback(uint256 fee0, uint256 fee1, bytes calldata) external {
        uint256[2] memory f = flashAmounts[msg.sender];
        _callback(f[0] + fee0, f[1] + fee1);
    }
}
