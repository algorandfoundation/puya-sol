// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

contract MemoryAbiArrayMsize {
    function canonical(uint n) external pure returns (uint after_, uint free) {
        abi.encode(new uint[](n));
        assembly { after_ := msize() free := mload(0x40) }
    }
    function packed(uint n) external pure returns (uint after_, uint free) {
        abi.encodePacked(bytes1(0xab), new uint[](n));
        assembly { after_ := msize() free := mload(0x40) }
    }
    function selector(uint n) external pure returns (uint after_, uint free) {
        abi.encodeWithSelector(bytes4(0x12345678), new uint[](n));
        assembly { after_ := msize() free := mload(0x40) }
    }
}
