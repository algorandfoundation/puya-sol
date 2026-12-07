// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

import {Global, Txn} from "libs/AVM.sol";

/// Initializers that read the transaction run in `__postInit`, after the create transaction.
contract TxnApplicationId {
    uint64 public immutable createdAs = Txn.applicationId();
    uint64 public immutable createdId = Global.currentApplicationId();

    function ids() external view returns (uint64, uint64) {
        return (Txn.applicationId(), Global.currentApplicationId());
    }
}
