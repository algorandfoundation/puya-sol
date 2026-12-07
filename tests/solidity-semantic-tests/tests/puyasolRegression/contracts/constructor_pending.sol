// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

/// The constructor locks the initializer (the OpenZeppelin `_disableInitializers`
/// shape) and writes a mapping, which defers it to `__postInit`.
contract Gate {
    address public owner;
    uint256 public hits; // keeps `owner` alone in its slot (an ARC4 address is 32 bytes)
    bool public initialized;
    mapping(uint256 => uint256) public m;

    constructor() {
        initialized = true;
        m[1] = 1;
    }

    function initialize(address o) external {
        require(!initialized, "locked");
        initialized = true;
        owner = o;
    }

    fallback() external {
        hits += 1;
    }
}
