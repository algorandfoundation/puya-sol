// SPDX-License-Identifier: MIT
pragma solidity ^0.8.24;

// --reentrant-calls (box-backed transient storage): Uniswap V4's flash accounting in miniature. The lock and the
// per-caller deltas live in transient storage at hashed slots, set by the outer unlock frame and updated
// by the re-entrant frames; unlock requires every delta settled.
interface IFlashCallback {
    function callback(uint256 x) external returns (uint256);
}

contract TPool {
    bytes32 constant LOCK = 0xc090fc4683624cfc3884e9d8de5eca132f2d0ec062aff75d43c0465d5ceeab23;
    uint256 public total;

    function _deltaSlot(address who) internal pure returns (bytes32) {
        return keccak256(abi.encode(who, uint256(7)));
    }

    function _locked() internal view returns (bool open) {
        assembly { open := tload(LOCK) }
    }

    function deltaOf(address who) public view returns (int256 d) {
        bytes32 s = _deltaSlot(who);
        assembly { d := tload(s) }
    }

    function _add(address who, int256 amount) internal {
        bytes32 s = _deltaSlot(who);
        int256 next = deltaOf(who) + amount;
        assembly { tstore(s, next) }
    }

    function unlock(uint256 x) external returns (uint256 r) {
        require(!_locked(), "already unlocked");
        assembly { tstore(LOCK, 1) }
        r = IFlashCallback(msg.sender).callback(x);
        require(deltaOf(msg.sender) == 0, "unsettled");
        assembly { tstore(LOCK, 0) }
    }

    function swap(int256 amount) external {
        require(_locked(), "locked");
        total += uint256(amount);
        _add(msg.sender, amount);
    }

    function settle(int256 amount) external {
        require(_locked(), "locked");
        _add(msg.sender, -amount);
    }

    function isUnlocked() external view returns (bool) {
        return _locked();
    }
}

contract TRouter is IFlashCallback {
    TPool public pool;
    int256 public midDelta;
    bool public skipSettle;

    function setPool(address p, bool skip) external {
        pool = TPool(p);
        skipSettle = skip;
    }

    function go(uint256 x) external returns (uint256) {
        return pool.unlock(x);
    }

    function callback(uint256 x) external returns (uint256) {
        require(msg.sender == address(pool), "only pool");
        pool.swap(int256(x));
        midDelta = pool.deltaOf(address(this));
        if (!skipSettle) pool.settle(int256(x));
        return x;
    }
}
