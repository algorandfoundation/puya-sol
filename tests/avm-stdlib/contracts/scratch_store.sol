// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

import {Scratch} from "libs/AVM.sol";

// Scratch.store beside the two reads of what it wrote: in the same transaction and from a later one of the group.
contract ScratchStore {
    function store(uint64 slot, uint64 value) public { Scratch.store(slot, value); }

    function storeThenLoad(uint64 slot, uint64 value) public returns (uint64) {
        Scratch.store(slot, value);
        return Scratch.loadSelf(slot);
    }

    function storeTwice(uint64 slot, uint64 first, uint64 second) public returns (uint64, uint64) {
        Scratch.store(slot, first);
        uint64 afterFirst = Scratch.loadSelf(slot);
        Scratch.store(slot, second);
        return (afterFirst, Scratch.loadSelf(slot));
    }

    function loadSelf(uint64 slot) public view returns (uint64) { return Scratch.loadSelf(slot); }

    function loadFrom(uint64 groupIndex, uint64 slot) public view returns (uint64) {
        return Scratch.load(groupIndex, slot);
    }
}
