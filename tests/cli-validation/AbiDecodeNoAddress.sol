// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

import {ARC4} from "libs/AVM.sol";

contract AbiDecodeNoAddress {
    struct Pair { uint64 a; bytes32 b; }

    function plain(bytes memory data) external pure returns (uint256, bytes memory, Pair memory) {
        return abi.decode(data, (uint256, bytes, Pair));
    }

    // ARC-4 data keeps the whole 32-byte account: no opt-in.
    function arc4(bytes memory wire) external pure returns (address) {
        return abi.decode(ARC4.decode(wire), (address));
    }
}
