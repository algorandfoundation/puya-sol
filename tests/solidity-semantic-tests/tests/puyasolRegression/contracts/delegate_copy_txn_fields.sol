// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

import {Txn, Global} from "libs/AVM.sol";

contract TxnCopy {
    function ids() external view returns (bool) {
        return Txn.applicationId() == Global.currentApplicationId() && Txn.firstValid() <= Txn.lastValid();
    }

    function noteLength() external view returns (uint256) {
        return Txn.note().length;
    }
}
