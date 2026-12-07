// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

contract MemoryCodegenReadonly {
    function retained() external pure returns (uint size, uint end, uint payload) {
        size = abi.encode(uint(7)).length;
        assembly {
            end := mload(0x40)
            payload := mload(0xa0)
        }
    }
    function zeroAndUnaligned() external pure returns (uint value, uint zero) {
        uint[] memory a = new uint[](1);
        zero = a[0];
        assembly { value := mload(add(a, 1)) }
    }
    function crossPage() external pure returns (uint value) {
        bytes memory a = new bytes(3968);
        a[3935] = 0x12;
        a[3936] = 0x34;
        assembly { value := mload(add(a, 3967)) }
    }
    function unusedWrites() private pure {
        assembly { mstore(mload(0x40), 1) }
    }
}
