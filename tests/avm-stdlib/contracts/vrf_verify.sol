// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

import {Crypto} from "libs/AVM.sol";

contract VrfVerify {
    function verify(bytes memory message, bytes memory proof, bytes memory pubKey)
        public pure returns (bytes memory, bool)
    {
        return Crypto.vrfVerify(message, proof, pubKey);
    }
}
