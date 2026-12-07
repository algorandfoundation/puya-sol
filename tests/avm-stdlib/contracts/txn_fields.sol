// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

import {Txn, Global, Group} from "libs/AVM.sol";

// Fields of the calling transaction, of its group and of the application's creation.
contract TxnFields {
    function lease() public view returns (bytes32) { return Txn.lease(); }
    function txnId() public view returns (bytes32) { return Txn.id(); }
    function rekeyTo() public view returns (address) { return Txn.rekeyTo(); }
    function onCompletion() public view returns (uint64) { return Txn.onCompletion(); }
    function appArg(uint64 i) public view returns (bytes memory) { return Txn.appArg(i); }

    function creator() public view returns (address) { return Global.creatorAddress(); }
    function groupId() public view returns (bytes32) { return Global.groupId(); }

    function assetAmount(uint64 i) public view returns (uint64) { return Group.txnAssetAmount(i); }
    function assetId(uint64 i) public view returns (uint64) { return Group.txnAssetId(i); }
    function assetReceiver(uint64 i) public view returns (address) { return Group.txnAssetReceiver(i); }
}
