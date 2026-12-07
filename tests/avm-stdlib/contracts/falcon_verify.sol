// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

import {Crypto, Scratch} from "libs/AVM.sol";

// Crypto.falconVerify of a signature under a valid key. A Falcon-1024 key (1,793 bytes) and a signature do not fit
// in the arguments of one call (2,048 bytes in all): an earlier application call of the group leaves the key in its
// scratch slot, and the verifying call reads it there.
contract FalconVerify {
    uint64 constant KEY_SLOT = 100;

    function stageKey(bytes memory publicKey) public { Scratch.storeBytes(KEY_SLOT, publicKey); }

    function verify(uint64 keyCall, bytes memory message, bytes memory signature) public view returns (bool) {
        return Crypto.falconVerify(message, signature, Scratch.loadBytes(keyCall, KEY_SLOT));
    }
}
