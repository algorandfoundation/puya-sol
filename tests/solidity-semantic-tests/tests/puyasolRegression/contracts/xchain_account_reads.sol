// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

import "libs/AVM.sol";

// Under the xchain account model an address names one account for payments and reads alike: the balance, minimum
// balance and asset reads of a 160-bit identity E read A(E), where payments to E go.
contract XchainReads {
    uint64 public asset;

    receive() external payable {}

    function payout(address to, uint256 amount) external {
        payable(to).transfer(amount);
    }

    function nativeBalance(address who) external view returns (uint256) {
        return who.balance;
    }

    function yulBalance(address who) external view returns (uint256 b) {
        assembly { b := balance(who) }
    }

    function avmBalance(address who) external view returns (uint64) {
        return Account.balance(who);
    }

    function avmMinBalance(address who) external view returns (uint64) {
        return Account.minBalance(who);
    }

    function create() external returns (uint64) {
        asset = Asset.create(1000, 0, "Reads", "RD");
        return asset;
    }

    function sendAsset(address to, uint64 amount) external {
        Asset.transfer(asset, address(this), to, amount);
    }

    function assetBalance(address who) external view returns (uint256) {
        return Asset.balance(who, asset);
    }
}
