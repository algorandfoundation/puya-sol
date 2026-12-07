// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

/// O20: concatenations and packed/ABI encodings of entry calldata bytes/strings stay one stack value.
contract EntryArgConcat {
    function cat(bytes calldata a, string calldata b, bytes calldata c) external pure returns (bytes memory) {
        return bytes.concat(a, bytes(b), c);
    }
    function packed(bytes calldata a, uint16 n, string calldata b) external pure returns (bytes32) {
        return keccak256(abi.encodePacked(a, n, b));
    }
    function encoded(bytes calldata a, string calldata b) external pure returns (bytes memory) {
        return abi.encode(a, b);
    }
    function twice(bytes calldata a) external pure returns (bytes memory) {
        return bytes.concat(a, a[1:], a);
    }
    function joined(string calldata a, string calldata b) external pure returns (string memory) {
        return string.concat(a, "-", b);
    }
}
