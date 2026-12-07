// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

/// solc's ABI decoder writes a zero word after a `bytes` payload it copies to memory. `new uint256[](n)` takes
/// 32 + 32n bytes from 0x80; with n = 121 and a 22-byte payload the copy ends at 4086, so that word lies across
/// the boundary of a 4,096-byte memory page. It was written with the writer for words inside one page.
contract AbiBytesPageEnd {
    function fromCalldata(bytes calldata data, uint256 n) external pure returns (uint256 r) {
        new uint256[](n);
        bytes memory b = data;
        assembly { r := msize() }
    }
    function fromDecode(bytes calldata data, uint256 n) external pure returns (uint256 r) {
        new uint256[](n);
        bytes memory b = abi.decode(data, (bytes));
        assembly { r := msize() }
    }
    // The payload itself read back after the copy, for the same placements.
    function readBack(bytes calldata data, uint256 n) external pure returns (bytes memory b, uint256 r) {
        new uint256[](n);
        b = data;
        assembly { r := msize() }
    }
}
