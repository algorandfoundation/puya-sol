// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

contract MemoryScratchMode {
    function dynamicNeighbor() external pure returns (uint value) {
        uint[] memory a = new uint[](1);
        uint[] memory b = new uint[](1); b[0] = 7;
        assembly { value := mload(add(a, 96)) }
    }
    function first() internal pure returns (uint value) {
        assembly { value := mload(0x80) }
    }
    function crossFrame() external pure returns (uint) {
        uint[1] memory a; a[0] = 7;
        return first();
    }
    function make() internal pure { uint[1] memory a; a[0] = 7; }
    function calleeObject() external pure returns (uint value) {
        make();
        assembly { value := mload(0x80) }
    }
    function temporary() external pure returns (uint value) {
        new bytes(32);
        assembly { value := mload(0x40) }
    }
    function largeTemporary() external pure returns (uint value) {
        new bytes(5000);
        assembly { value := mload(0x40) }
    }
    function encoded() internal pure returns (uint) { return abi.encode(uint(7)).length; }
    function calleeEncoded() external pure returns (uint value) {
        uint size = encoded();
        assembly { value := mload(0xa0) }
        return value + size;
    }
    function boundEncoded() external pure returns (uint value) {
        bytes memory b = abi.encode(uint(7));
        assembly { value := add(mload(0x40), mload(add(b, 32))) }
    }
}
