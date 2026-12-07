// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// A contract whose constructor takes arguments, so its construction is deferred to __postInit. The constructor
// writes an immutable, plain state, a mapping entry, a dynamic array and an internal function pointer, logs an
// event and calls a function the runtime calls too; the runtime reads all of it back.
contract Vault {
    uint256 public immutable cap;
    address public owner;
    mapping(address => uint256) public balances;
    uint256[] public history;
    function() internal view returns (uint256) reader;

    event Made(uint256 cap);

    constructor(uint256 _cap, uint256 seed) {
        cap = _cap;
        owner = msg.sender;
        balances[msg.sender] = seed;
        note(seed);
        note(_cap);
        reader = twice;
        emit Made(_cap);
    }

    function note(uint256 value) internal {
        history.push(value);
    }

    function twice() internal view returns (uint256) {
        return cap * 2;
    }

    function read() external view returns (uint256) {
        return reader();
    }

    function deposit(uint256 amount) external returns (uint256) {
        balances[msg.sender] += amount;
        note(amount);
        return balances[msg.sender];
    }

    function historyLength() external view returns (uint256) {
        return history.length;
    }

    function ownerIsSender() external view returns (bool) {
        return owner == msg.sender;
    }
}
