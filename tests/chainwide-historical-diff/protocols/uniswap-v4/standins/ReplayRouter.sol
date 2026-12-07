// SPDX-License-Identifier: MIT
pragma solidity ^0.8.24;

interface IReplayPoolManager {
    function unlock(bytes calldata data) external returns (bytes memory);
    function exttload(bytes32 slot) external view returns (bytes32);
    function take(address currency, address to, uint256 amount) external;
    function sync(address currency) external;
    function settle() external payable returns (uint256);
}

interface IReplayMintable {
    function mint(address to, uint256 amount) external;
}

/// A third-party integrator in the replay (same code on both legs): it unlocks the PoolManager and, in the
/// callback, makes the PoolManager calls the integrator made on mainnet, in order. Token payments into the
/// PoolManager that the integrator made between `sync` and `settle` are minted there (StandInERC20) just before
/// the call: `prepay` of `token`, the amount mainnet's settle() reported. The integrator's other calls into the
/// system go through `exec`, so the integrator has one identity (this app) everywhere.
contract ReplayRouter {
    receive() external payable {}

    struct Action {
        address token;
        uint256 prepay;
        uint256 value;        // native value sent with the call (a native settle)
        bytes call;
    }

    address public immutable poolManager;

    constructor(address poolManager_) {
        poolManager = poolManager_;
    }

    /// `currencies`: every currency the actions touch; the router settles what is left of each after them
    /// (the replay's redenominated native amounts round: mainnet's exact takes leave a residue)
    function replay(Action[] calldata actions, address[] calldata currencies) external payable returns (bytes memory) {
        return IReplayPoolManager(poolManager).unlock(abi.encode(actions, currencies));
    }

    /// any other call the integrator made (a view, UniversalRouter.execute, ...), with the integrator as msg.sender
    /// and the native value it sent (held by this router: the harness funds it)
    function exec(address target, bytes calldata data, uint256 value) external payable returns (bytes memory) {
        (bool ok, bytes memory result) = target.call{value: value}(data);
        if (!ok) {
            assembly {
                revert(add(result, 32), mload(result))
            }
        }
        return result;
    }

    /// the integrator's calls of one mainnet transaction (sync before unlock: the PoolManager's transient state
    /// lives for the transaction), each one of the calls above; their results are not returned (log limits)
    function batch(bytes[] calldata calls) external {
        for (uint256 i = 0; i < calls.length; i++) {
            (bool ok, bytes memory result) = address(this).call(calls[i]);
            if (!ok) {
                assembly {
                    revert(add(result, 32), mload(result))
                }
            }
        }
    }

    function unlockCallback(bytes calldata data) external returns (bytes memory) {
        require(msg.sender == poolManager, "ReplayRouter: not the PoolManager");
        (Action[] memory actions, address[] memory currencies) = abi.decode(data, (Action[], address[]));
        for (uint256 i = 0; i < actions.length; i++) {
            if (actions[i].prepay != 0) IReplayMintable(actions[i].token).mint(poolManager, actions[i].prepay);
            (bool ok, bytes memory result) = poolManager.call{value: actions[i].value}(actions[i].call);
            if (!ok) {
                assembly {
                    revert(add(result, 32), mload(result))
                }
            }
        }
        IReplayPoolManager pm = IReplayPoolManager(poolManager);
        for (uint256 i = 0; i < currencies.length; i++) {
            int256 d = int256(uint256(pm.exttload(keccak256(abi.encode(address(this), currencies[i])))));
            if (d > 0) {
                pm.take(currencies[i], address(this), uint256(d));
            } else if (d < 0) {
                pm.sync(currencies[i]);
                if (currencies[i] == address(0)) {
                    pm.settle{value: uint256(-d)}();
                } else {
                    IReplayMintable(currencies[i]).mint(poolManager, uint256(-d));
                    pm.settle();
                }
            }
        }
        return "";
    }
}
