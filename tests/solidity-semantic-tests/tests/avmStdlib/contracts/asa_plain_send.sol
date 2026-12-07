// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

import "libs/AVM.sol";

// Asset.transfer from this contract is a plain send unless the contract
// is the asset's clawback; from anyone else it is a clawback.
contract AsaPlainSend {
    function optInto(uint64 assetId) external { Asset.optIn(assetId); }
    function send(uint64 assetId, address to, uint64 amount) external {
        Asset.transfer(assetId, address(this), to, amount);
    }
    function sendFrom(uint64 assetId, address from, address to, uint64 amount) external {
        Asset.transfer(assetId, from, to, amount);
    }
    function bal(uint64 assetId, address holder) external view returns (uint256) {
        return Asset.balance(holder, assetId);
    }
}
