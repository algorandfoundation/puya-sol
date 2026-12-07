// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

import "libs/AVM.sol";

// Coverage lane for EVERY AVM.asa* intrinsic (itxn/AsaIntrinsics.cpp): the
// lifecycle create → reads → transfer/clawback → freeze → optIn → destroy.
// The creating app is all four ASA roles and holds the supply.
contract AsaKit {
    uint64 public asset;
    uint64 public coldAsset;

    function bitLength(uint256 value) external pure returns (uint256) {
        return Bits.bitLength(value);
    }

    function create() external returns (uint64) {
        asset = Asset.create(100000, 2, "Kit Token", "KIT");
        return asset;
    }

    // 5-arg form: default_frozen — holders are frozen on opt-in; only the
    // contract's clawback moves units.
    function createFrozen() external returns (uint64) {
        coldAsset = Asset.create(500, 0, "Cold", "COLD", true);
        return coldAsset;
    }

    function meta()
        external view
        returns (string memory, string memory, uint8, uint256)
    {
        return (
            Asset.name(asset),
            Asset.unitName(asset),
            Asset.decimals(asset),
            Asset.totalSupply(asset)
        );
    }

    function bal(address holder) external view returns (uint256) {
        return Asset.balance(holder, asset);
    }

    function coldBal(address holder) external view returns (uint256) {
        return Asset.balance(holder, coldAsset);
    }

    function send(address to, uint64 amount) external {
        Asset.transfer(asset, address(this), to, amount);
    }

    function sendCold(address to, uint64 amount) external {
        Asset.transfer(coldAsset, address(this), to, amount);
    }

    function claw(address from, address to, uint64 amount) external {
        Asset.transfer(asset, from, to, amount);
    }

    function setFreeze(address holder, bool frozen) external {
        Asset.freeze(asset, holder, frozen);
    }

    function optInto(uint64 assetId) external {
        Asset.optIn(assetId);
    }

    function foreignBal(uint64 assetId) external view returns (uint256) {
        return Asset.balance(address(this), assetId);
    }

    function destroy() external {
        Asset.destroy(asset);
    }
}
