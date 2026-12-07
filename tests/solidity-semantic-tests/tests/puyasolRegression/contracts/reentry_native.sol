// SPDX-License-Identifier: MIT
pragma solidity ^0.8.24;

// --reentrant-calls with native value (the Uniswap V4 settle/take shape): the router sends ETH with its call,
// unlocks the pool, and in the pool's callback (the router re-entered: its frame) pays the pool's settle with value
// and has the pool (re-entered: its frame) pay a native take out to the user.
interface INCallback {
    function cb(bytes calldata data) external returns (bytes memory);
}

contract NPool {
    mapping(address => int256) public delta;

    function unlock(bytes calldata data) external returns (bytes memory) {
        return INCallback(msg.sender).cb(data);
    }

    function settle() external payable {
        delta[msg.sender] += int256(msg.value);
    }

    function take(address payable to, uint256 amount) external {
        delta[msg.sender] -= int256(amount);
        to.transfer(amount);
    }

    function bal() external view returns (uint256) {
        return address(this).balance;
    }

    receive() external payable {}
}

contract NRouter is INCallback {
    NPool public pool;

    function set(NPool p) external {
        pool = p;
    }

    /// the take pays this router (an app: an EVM-style address of an account is not that account on the AVM)
    function go(uint256 amountIn, uint256 amountOut) external payable returns (uint256) {
        pool.unlock(abi.encode(amountIn, amountOut, address(this)));
        return address(this).balance;
    }

    function cb(bytes calldata data) external returns (bytes memory) {
        require(msg.sender == address(pool), "only pool");
        (uint256 amountIn, uint256 amountOut, address user) = abi.decode(data, (uint256, uint256, address));
        pool.settle{value: amountIn}();
        pool.take(payable(user), amountOut);
        return "";
    }

    receive() external payable {}
}
