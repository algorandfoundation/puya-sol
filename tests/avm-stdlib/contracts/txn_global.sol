// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

import {Txn, Global, Group, Account} from "libs/AVM.sol";

contract C {
    function txnSender() public view returns (address) { return Txn.sender(); }
    function txnFee() public view returns (uint64) { return Txn.fee(); }
    function txnFirstValid() public view returns (uint64) { return Txn.firstValid(); }
    function txnApplicationId() public view returns (uint64) { return Txn.applicationId(); }
    function txnTypeEnum() public view returns (uint64) { return Txn.typeEnum(); }
    function txnNumAppArgs() public view returns (uint64) { return Txn.numAppArgs(); }
    function txnGroupIndex() public view returns (uint64) { return Txn.groupIndex(); }

    function globAppId() public view returns (uint64) { return Global.currentApplicationId(); }
    function globAppAddr() public view returns (address) { return Global.currentApplicationAddress(); }
    function globTimestamp() public view returns (uint64) { return Global.latestTimestamp(); }
    function globRound() public view returns (uint64) { return Global.round(); }
    function globBudget() public view returns (uint64) { return Global.opcodeBudget(); }
    function globCallerAppId() public view returns (uint64) { return Global.callerApplicationId(); }
    function accountMinBalance(address a) public view returns (uint64) { return Account.minBalance(a); }
    function accountBalance(address a) public view returns (uint64) { return Account.balance(a); }

    function groupSize() public view returns (uint64) { return Group.size(); }
}
