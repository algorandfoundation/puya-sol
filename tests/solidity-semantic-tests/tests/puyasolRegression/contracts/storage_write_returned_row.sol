// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// Index write through a storage array returned by an internal function.
contract StorageWriteReturnedRow {
    uint256[][] aa;
    function rowRef() internal view returns (uint256[] storage) { return aa[0]; }
    function viaCall() external returns (uint256) { delete aa; aa.push(); aa[0].push(1); aa[0].push(2); rowRef()[1] = 5; return aa[0][1]; }
}
