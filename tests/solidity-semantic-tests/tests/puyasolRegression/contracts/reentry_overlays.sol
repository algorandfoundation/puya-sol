// SPDX-License-Identifier: MIT
pragma solidity ^0.8.24;

// --reentrant-calls: the Uniswap V4 hook write-back shape (FewETHHook, mainnet tx 0x9cce745d...): the pool is
// re-entered by the router's callback (depth 1) and again by the hook inside swap (depth 2), which takes,
// syncs and settles with native value. Lock and deltas are transient (hashed slots), the rest persistent.
interface IUnlockCallback {
    function unlockCallback(bytes calldata data) external returns (bytes memory);
}

interface IMockHook {
    function beforeSwap(uint256 amount) external;
}

contract MockPoolManager {
    bytes32 constant LOCK = 0xc090fc4683624cfc3884e9d8de5eca132f2d0ec062aff75d43c0465d5ceeab23;
    bytes32 constant COUNT = 0x7d4b3164c6e45b97e7d87b7125a44c5828d005af88f9d751cfd78729c5d99a0b;

    uint256 public price;
    uint256 public swaps;
    uint256 public synced;
    mapping(address => uint256) public paid;

    function _slot(address who) internal pure returns (bytes32) {
        return keccak256(abi.encode(who, uint256(1)));
    }

    function delta(address who) public view returns (int256 d) {
        bytes32 s = _slot(who);
        assembly { d := tload(s) }
    }

    function _account(address who, int256 change) internal {
        bytes32 s = _slot(who);
        int256 prev = delta(who);
        int256 next = prev + change;
        assembly { tstore(s, next) }
        uint256 c;
        assembly { c := tload(COUNT) }
        if (prev == 0 && next != 0) c += 1;
        else if (prev != 0 && next == 0) c -= 1;
        assembly { tstore(COUNT, c) }
    }

    modifier onlyUnlocked() {
        bool u;
        assembly { u := tload(LOCK) }
        require(u, "locked");
        _;
    }

    function isUnlocked() external view returns (bool u) {
        assembly { u := tload(LOCK) }
    }

    function unlock(bytes calldata data) external returns (bytes memory r) {
        bool u;
        assembly { u := tload(LOCK) }
        require(!u, "already unlocked");
        assembly { tstore(LOCK, 1) }
        r = IUnlockCallback(msg.sender).unlockCallback(data);
        uint256 c;
        assembly { c := tload(COUNT) }
        require(c == 0, "unsettled");
        assembly { tstore(LOCK, 0) }
    }

    function swap(uint256 amount, address hook) external onlyUnlocked returns (int256) {
        if (hook != address(0)) IMockHook(hook).beforeSwap(amount);
        price += amount;
        swaps += 1;
        _account(msg.sender, int256(amount));
        return int256(amount);
    }

    function take(address to, uint256 amount) external virtual onlyUnlocked {
        paid[to] += amount;
        _account(msg.sender, int256(amount));
    }

    function sync() external onlyUnlocked {
        synced += 1;
    }

    function settle() external payable onlyUnlocked returns (uint256) {
        _account(msg.sender, -int256(msg.value));
        return msg.value;
    }

    function credit(uint256 amount) external onlyUnlocked {
        _account(msg.sender, -int256(amount));
    }
}

// A second chunk of the pool (same storage layout): the split test routes take's selector to it. It pays 10x so
// the test sees which program ran.
contract MockPoolManagerAlt is MockPoolManager {
    function take(address to, uint256 amount) external override onlyUnlocked {
        paid[to] += 10 * amount;
        _account(msg.sender, int256(amount));
    }
}

contract MockHook is IMockHook {
    MockPoolManager public pool;
    uint256 public calls;
    uint256 public seenPrice;

    function setPool(address p) external {
        pool = MockPoolManager(p);
    }

    function beforeSwap(uint256 amount) external {
        require(msg.sender == address(pool), "only pool");
        uint256 x = amount / 2;
        seenPrice = pool.price();          // a read through the frames above
        pool.take(address(this), x);       // depth-2 re-entry: writes
        pool.sync();
        pool.settle{value: x}();           // native value into the pool
        calls += 1;
    }

    receive() external payable {}
}

contract MockRouter is IUnlockCallback {
    MockPoolManager public pool;
    address public hook;
    int256 public swapDelta;

    function set(address p, address h) external {
        pool = MockPoolManager(p);
        hook = h;
    }

    function go(uint256 amount) external returns (uint256) {
        bytes memory r = pool.unlock(abi.encode(amount));
        return abi.decode(r, (uint256));
    }

    /// PositionManager's shape: each payload a self-delegatecall (the pool calls back while the copy runs)
    function multicall(bytes[] calldata data) external returns (bytes[] memory results) {
        results = new bytes[](data.length);
        for (uint256 i = 0; i < data.length; i++) {
            (bool ok, bytes memory r) = address(this).delegatecall(data[i]);
            require(ok, "multicall");
            results[i] = r;
        }
    }

    function unlockCallback(bytes calldata data) external returns (bytes memory) {
        require(msg.sender == address(pool), "only pool");
        uint256 amount = abi.decode(data, (uint256));
        swapDelta = pool.swap(amount, hook);
        pool.credit(amount);
        return abi.encode(pool.price());
    }
}
