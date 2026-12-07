// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// A contract created inside a library function, internal and public: either runs in the calling contract.
contract Child {
    uint256 public x;
    constructor(uint256 a) { x = a; }
}

library Deployer {
    function deploy(uint256 a) internal returns (Child) { return new Child(a); }
    function deployPublic(uint256 a) public returns (Child) { return new Child(a + 1); }
}

contract Factory {
    function make(uint256 a) external returns (uint256) { return Deployer.deploy(a).x(); }
    function makePublic(uint256 a) external returns (uint256) { return Deployer.deployPublic(a).x(); }
    function makeBoth(uint256 a) external returns (uint256) {
        Child first = Deployer.deploy(a);
        Child second = Deployer.deployPublic(a);
        return first.x() * 1000 + second.x();
    }
}
