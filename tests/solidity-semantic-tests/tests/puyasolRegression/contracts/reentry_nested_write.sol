// SPDX-License-Identifier: MIT
pragma solidity ^0.8.24;

/// Uniswap V3 SwapRouter.exactOutput's shape: each hop's swap calls the router back, the callback of the last hop
/// (the deepest re-entry) writes `cached`, the outermost frame reads it after its call returns.
interface ICallback {
    function callback(uint256 hops) external;
}

contract HopPool {
    uint256 public swaps;

    function swap(uint256 hops) external {
        swaps += 1;
        ICallback(msg.sender).callback(hops);
    }
}

contract HopRouter is ICallback {
    uint256 private constant EMPTY = type(uint256).max;
    uint256 public cached = EMPTY;
    uint256 public seen;
    address[3] public pools;

    function set(address a, address b, address c) external {
        pools = [a, b, c];
    }

    function exactOutput(uint256 hops) public returns (uint256 got) {
        HopPool(pools[0]).swap(hops);
        got = cached;
        require(got != EMPTY, "cache not written");
        cached = EMPTY;
    }

    function callback(uint256 hops) external {
        if (hops > 1) {
            HopPool(pools[4 - hops]).swap(hops - 1);
        } else {
            seen += 1;
            cached = 40 + seen;
        }
    }

    function multicall(bytes[] calldata data) external returns (bytes[] memory results) {
        results = new bytes[](data.length);
        for (uint256 i = 0; i < data.length; i++) {
            (bool ok, bytes memory r) = address(this).delegatecall(data[i]);
            require(ok, "multicall");
            results[i] = r;
        }
    }
}
