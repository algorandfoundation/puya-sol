// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

type Owner is address;

contract AbiDecodeNestedAddress {
    struct Entry { uint8 tag; Owner[2] owners; }

    function nested(bytes memory data) external pure returns (uint256) {
        (uint256 n, Entry[] memory entries) = abi.decode(data, (uint256, Entry[]));
        return n + entries.length;
    }
}
