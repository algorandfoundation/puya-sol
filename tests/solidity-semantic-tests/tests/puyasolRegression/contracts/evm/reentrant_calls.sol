// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

// --reentrant-calls: the Uniswap V4 unlock-callback shape. Router.go calls Pool.unlock, which calls back
// Router.callback (Router re-entered), which calls Pool.add twice (Pool re-entered) before unlock checks
// the accounting.
interface ICallback {
    function callback(uint256 x) external returns (uint256);
}

contract Pool {
    uint256 public total;
    bool public unlocked;
    address public lastCaller;
    uint256 public calls;

    function unlock(uint256 x) external returns (uint256 r) {
        require(!unlocked, "already unlocked");
        unlocked = true;
        r = ICallback(msg.sender).callback(x);
        unlocked = false;
        require(total == r, "accounting");
    }

    function add(uint256 x) external returns (uint256) {
        require(unlocked, "locked");
        total += x;
        calls += 1;
        lastCaller = msg.sender;
        return total;
    }
}

contract Router is ICallback {
    Pool public pool;
    uint256 public seen;

    function setPool(address p) external {
        pool = Pool(p);
    }

    function go(uint256 x) external returns (uint256) {
        return pool.unlock(x);
    }

    function callback(uint256 x) external returns (uint256) {
        require(msg.sender == address(pool), "only pool");
        seen = x;
        pool.add(x);
        return pool.add(x);
    }
}
