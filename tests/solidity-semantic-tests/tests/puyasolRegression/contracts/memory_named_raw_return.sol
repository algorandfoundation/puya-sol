// SPDX-License-Identifier: MIT
pragma solidity ^0.8.34;

contract MemoryNamedRawReturn {
    function bytesResult(bool raw) external pure returns (bytes memory result) {
        result = hex"112233";
        bytes memory aliasOfResult = result;
        assembly {
            let pointer := add(result, 32)
            mstore8(pointer, 0x99)
        }
        require(aliasOfResult[0] == 0x99);
        if (raw) {
            bytes memory encoded = abi.encode(result);
            assembly { return(add(encoded, 32), mload(encoded)) }
        }
    }

    function tupleResult(bool raw) external pure returns (bytes memory result, uint256 count) {
        result = hex"112233";
        count = 7;
        assembly { mstore8(add(result, 33), 0x88) }
        if (raw) {
            bytes memory encoded = abi.encode(result, count);
            assembly { return(add(encoded, 32), mload(encoded)) }
        }
    }

    function selfCall(bool raw) external view returns (bytes memory) {
        return this.bytesResult(raw);
    }
}
