// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

/// solc clears the word after a `bytes` payload it decodes or copies from calldata into memory, past the free memory
/// pointer: assembly that wrote there first reads zero.
contract AbiInputTrailingWord {
    function dirtyAboveFreePointer() internal pure {
        assembly {
            let p := mload(0x40)
            for { let i := 0 } lt(i, 8) { i := add(i, 1) } { mstore(add(p, mul(i, 32)), not(0)) }
        }
    }

    function decoded(bytes calldata data) external pure returns (bytes32 tail, uint256 len) {
        dirtyAboveFreePointer();
        bytes memory b = abi.decode(data, (bytes));
        len = b.length;
        assembly { tail := mload(add(add(b, 32), mload(b))) }
    }

    function copied(bytes calldata data) external pure returns (bytes32 tail, uint256 len) {
        dirtyAboveFreePointer();
        bytes memory b = data;
        len = b.length;
        assembly { tail := mload(add(add(b, 32), mload(b))) }
    }
}
