// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

contract MemoryDirtyDefaults {
    struct Wide { uint a; uint8 b; uint c; }
    function bytesZero(uint n, uint index) external pure returns (uint) {
        assembly { mstore(add(add(mload(0x40), 32), index), not(0)) }
        bytes memory b = new bytes(n);
        return uint8(b[index]);
    }
    function bytesPadding() external pure returns (bytes32 value) {
        assembly { mstore(add(mload(0x40), 32), not(0)) }
        bytes memory b = new bytes(1);
        assembly { value := mload(add(b, 32)) }
    }
    function wideArray() external pure returns (uint) {
        assembly { mstore(add(mload(0x40), 2), not(0)) }
        uint[] memory a = new uint[](1);
        return a[0];
    }
    function wideStruct() external pure returns (bool) {
        assembly {
            let p := mload(0x40)
            mstore(p, not(0))
            mstore(add(p, 32), not(0))
            mstore(add(p, 64), not(0))
        }
        Wide memory w;
        return w.a == 0 && w.b == 0 && w.c == 0;
    }
}
