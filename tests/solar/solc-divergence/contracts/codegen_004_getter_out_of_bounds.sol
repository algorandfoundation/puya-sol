// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

// Solar CODEGEN-004: solc's generated getters revert with empty data on an out-of-bounds index; ordinary indexing
// panics with 0x32.
contract GetterOutOfBounds {
    uint256[] public dynamicArray;
    uint256[2] public fixedArray;
    mapping(uint256 => uint256[]) public mappingOfArrays;
    uint256[][] public nested;

    constructor() {
        dynamicArray.push(1);
        fixedArray[1] = 2;
        mappingOfArrays[7].push(3);
        nested.push();
        nested[0].push(4);
    }

    function at(uint256 i) external view returns (uint256) { return dynamicArray[i]; }
}
