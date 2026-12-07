// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

import {Asset} from "libs/AVM.sol";

contract C {
    uint64 public createdAsa;

    function createIt() public returns (uint64) {
        uint64 id = Asset.create(1000, 0, "Test Token", "TEST");
        createdAsa = id;
        return id;
    }

    function optInSelf(uint64 assetId) public {
        Asset.optIn(assetId);
    }

    function totalSupplyOf(uint64 assetId) public view returns (uint256) {
        return Asset.totalSupply(assetId);
    }

    function balanceOfSelf(uint64 assetId) public view returns (uint256) {
        return Asset.balance(address(this), assetId);
    }

    function balanceOf(address holder, uint64 assetId) public view returns (uint256) {
        return Asset.balance(holder, assetId);
    }

    function sendTo(uint64 assetId, address to, uint64 amount) public {
        Asset.transfer(assetId, address(this), to, amount);
    }

    function destroyIt(uint64 assetId) public {
        Asset.destroy(assetId);
    }
}
