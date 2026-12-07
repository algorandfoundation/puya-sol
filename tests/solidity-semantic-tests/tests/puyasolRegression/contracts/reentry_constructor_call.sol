// SPDX-License-Identifier: MIT
pragma solidity ^0.8.24;

// --reentrant-calls: a constructor that calls another contract. It runs before the app's frames can be set up, so it
// calls out without a frame, as does a call made before the setup.
contract CtorRegistry {
    uint256 public count;

    function register() external returns (uint256) {
        return ++count;
    }
}

contract CtorRegistered {
    uint256 public id;

    constructor(CtorRegistry registry) {
        id = registry.register();
    }

    function again(CtorRegistry registry) external returns (uint256) {
        id = registry.register();
        return id;
    }
}
