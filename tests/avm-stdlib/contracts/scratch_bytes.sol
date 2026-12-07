// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

import {Scratch} from "libs/AVM.sol";

// Scratch.storeBytes beside Scratch.loadBytes of what it wrote, from a later application call of the group. Its
// `bytes memory` values put this program's memory in the top scratch slots, which the tests of scratch_store.sol
// write: the bytes variants have a fixture of their own.
contract ScratchBytes {
    function storeBytes(uint64 slot, bytes memory value) public { Scratch.storeBytes(slot, value); }

    function loadBytesFrom(uint64 groupIndex, uint64 slot) public view returns (bytes memory) {
        return Scratch.loadBytes(groupIndex, slot);
    }
}
