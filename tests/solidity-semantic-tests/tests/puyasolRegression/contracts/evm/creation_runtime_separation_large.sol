// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

import "./abi_encode_forms.sol";

// A runtime program of more than four pages (8,192 bytes) behind a small deferred constructor: the call that
// installs it carries more program bytes than the first four pages hold.
contract LargeRuntime is AbiEncodeForms {
    uint256 public tag;

    constructor(uint256 value) {
        tag = value;
    }
}
