// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

/// A push onto a storage array whose length word was set in assembly to the
/// largest lengths: solc's IR pipeline panics (0x41) when the old length is
/// not below 2^64, the legacy pipeline increments and writes the element.
contract PushLength {
    uint256[] arr;
    mapping(uint256 => uint256)[] maps;

    function setLength(uint256 n) external {
        assembly { sstore(arr.slot, n) }
    }

    function setMapsLength(uint256 n) external {
        assembly { sstore(maps.slot, n) }
    }

    function pushValue(uint256 v) external returns (uint256) {
        arr.push(v);
        return arr.length;
    }

    function pushEmpty() external returns (uint256) {
        arr.push();
        return arr.length;
    }

    function pushMap() external returns (uint256) {
        maps.push();
        return maps.length;
    }

    function length() external view returns (uint256) {
        return arr.length;
    }

    /// Data word `i` of arr, at keccak256(slot) + i.
    function dataWord(uint256 i) external view returns (uint256 w) {
        uint256 slot;
        assembly { slot := arr.slot }
        uint256 base = uint256(keccak256(abi.encode(slot)));
        assembly { w := sload(add(base, i)) }
    }
}
