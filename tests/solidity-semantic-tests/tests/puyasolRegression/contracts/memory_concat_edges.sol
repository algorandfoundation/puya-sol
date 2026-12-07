// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

contract MemoryConcatEdges {
    function dirtyTail(bool dynamic_) external pure returns (uint tail) {
        bytes memory a = hex"6162";
        assembly {
            let p := mload(0x40)
            mstore(p, not(0))
            mstore(add(p, 32), not(0))
            mstore(add(p, 64), not(0))
        }
        bytes memory b = dynamic_ ? bytes.concat(a) : bytes.concat(hex"6162");
        assembly { tail := mload(add(b, 34)) }
    }

    function rebind() external pure returns (bytes memory result, bytes memory current) {
        bytes memory a = hex"6162";
        result = bytes.concat(a, a = hex"6364");
        current = a;
    }
}
