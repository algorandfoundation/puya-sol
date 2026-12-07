// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

// Solar CODEGEN-005: a narrow index with dirty upper bits from assembly. solc indexes a storage array with the raw
// word (out of bounds for 0x101), and cleans memory-array indexes (index 1).
contract DirtyStorageArrayIndex {
    uint256[] internal s;
    uint256[2] internal f;

    constructor() {
        s.push(10);
        s.push(11);
        f[0] = 20;
        f[1] = 21;
    }

    function dirty() internal pure returns (uint8 i) {
        assembly { i := 0x101 }
    }

    function storageDynamic() external view returns (uint256) { return s[dirty()]; }
    function storageFixed() external view returns (uint256) { return f[dirty()]; }

    function memoryDynamic() external pure returns (uint256) {
        uint256[] memory a = new uint256[](2);
        a[1] = 31;
        return a[dirty()];
    }

    function memoryFixed() external pure returns (uint256) {
        uint256[2] memory a = [uint256(40), 41];
        return a[dirty()];
    }

    function calldataIndex(uint256[] calldata c) external pure returns (uint256) { return c[dirty()]; }

    function storageWrite() external returns (uint256) {
        s[dirty()] = 99;
        return s[1];
    }
}
