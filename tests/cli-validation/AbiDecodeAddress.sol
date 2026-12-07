// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

contract AbiDecodeAddress {
    function roundTrip() external view returns (address) {
        return abi.decode(abi.encode(msg.sender), (address));
    }
}
