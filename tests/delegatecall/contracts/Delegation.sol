// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

import {Global, Txn} from "libs/AVM.sol";

contract Logic {
    uint256 public count;
    address public lastSender;
    uint256 public lastValue;
    // EVM immutables live in code: a delegatecall reads the target's.
    uint256 public immutable factor = block.timestamp % 89 + 2;

    function scaled(uint256 x) external view returns (uint256) {
        return x * factor;
    }

    event Bumped(address indexed by, uint256 count);

    function bump(uint256 by) external payable returns (uint256) {
        count += by;
        lastSender = msg.sender;
        lastValue = msg.value;
        emit Bumped(msg.sender, count);
        return count;
    }

    function pay(uint256 amount) external {
        payable(msg.sender).transfer(amount);
    }

    function nested(address logic, uint256 by) external payable returns (uint256) {
        (bool ok, bytes memory ret) = logic.delegatecall(abi.encodeWithSelector(Logic.bump.selector, by));
        require(ok);
        return abi.decode(ret, (uint256)) + 1000;
    }

    /// Calls `relay`, which delegatecalls `into`: run as a copy, this code holds its caller's creator meanwhile
    /// (it delegates, see `nested`).
    function throughRelay(address relay, address into) external returns (address) {
        return Relay(relay).selfOf(into);
    }
}

/// A second caller: delegatecalls `logic`'s `self()`, which answers with the address of the contract it runs on.
contract Relay {
    function selfOf(address logic) external returns (address) {
        (bool ok, bytes memory ret) = logic.delegatecall(abi.encodeWithSelector(Caller.self.selector));
        require(ok);
        return abi.decode(ret, (address));
    }
}

contract Caller {
    uint256 public count;
    address public lastSender;
    uint256 public lastValue;

    function run(address logic, bytes calldata data) external payable returns (bytes memory) {
        (bool ok, bytes memory ret) = logic.delegatecall(data);
        require(ok);
        return ret;
    }

    function self() external view returns (address) {
        return address(this);
    }

    function who() external payable returns (address, uint256) {
        count += 1;
        return (msg.sender, msg.value);
    }

    /// An external self-call is a real CALL: msg.sender is this contract.
    function selfWho() external returns (address sender, uint256 value, uint256 counted) {
        (sender, value) = this.who{value: 7}();
        counted = count;
    }
}

/// OpenZeppelin Proxy._delegate shape: forward everything to the implementation.
contract Proxy {
    uint256 public count;
    address public lastSender;
    uint256 public lastValue;
    address immutable implementation;

    constructor(address impl) {
        implementation = impl;
    }

    fallback() external payable {
        address target = implementation;
        assembly {
            calldatacopy(0, 0, calldatasize())
            let ok := delegatecall(gas(), target, 0, calldatasize(), 0, 0)
            returndatacopy(0, 0, returndatasize())
            switch ok
            case 0 { revert(0, returndatasize()) }
            default { return(0, returndatasize()) }
        }
    }
}

/// Sends nothing: its copies need neither authority (3 inner transactions).
contract PureLogic {
    uint256 public count;

    function bump(uint256 by) external returns (uint256) {
        count += by;
        return count;
    }
}

/// Pays as the storage escrow, never delegates: only the escrow goes over.
contract PayLogic {
    uint256 public count;

    function pay(uint256 amount) external {
        count += 1;
        payable(msg.sender).transfer(amount);
    }
}

contract Child {
    address public parent;

    constructor() {
        parent = msg.sender;
    }
}

/// `new C()` inside a delegatecall: EVM creates it from the caller's address.
contract Factory {
    uint256 public count;

    function spawn() external returns (address) {
        count += 1;
        return address(new Child());
    }
}

/// `require(msg.sender == pool)` with a contract as the pool.
contract Guarded {
    address public pool;

    function setPool(address p) external { pool = p; }

    function onlyPool() external view returns (uint256) {
        require(msg.sender == pool, "not pool");
        return 1;
    }
}

contract Pool {
    function poke(address guarded) external returns (uint256) {
        return Guarded(guarded).onlyPool();
    }
}

/// Txn.applicationId() is the transaction's ApplicationID; these initializers run in `__postInit`.
contract Stamped {
    uint64 public immutable createdAs = Txn.applicationId();
    uint64 public immutable createdId = Global.currentApplicationId();

    function ids() external view returns (uint64, uint64) {
        return (Txn.applicationId(), Global.currentApplicationId());
    }
}
