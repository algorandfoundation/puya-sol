// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// Index write through a conversion of a struct field (not a root storage place).
contract StorageWriteStructField {
    struct N { string name; }
    N n;

    function write() external returns (bytes32) {
        n.name = "abc";
        bytes(n.name)[1] = "y";
        return keccak256(bytes(n.name));
    }
}
