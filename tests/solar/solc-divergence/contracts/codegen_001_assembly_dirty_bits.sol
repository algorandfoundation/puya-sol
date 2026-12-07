// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

// Solar CODEGEN-001: a narrow variable assigned in assembly keeps the raw word; solc cleans it where a use needs
// a canonical value (comparison, arithmetic, encoding), and copies or returns may carry the dirt back into assembly.
contract AssemblyDirtyBits {
    mapping(uint8 => uint256) internal m;

    function id(uint8 v) internal pure returns (uint8) { return v; }

    function compare() external pure returns (bool) {
        uint8 x;
        assembly { x := 0x1ff }
        return x == 0xff;
    }

    function arithmetic() external pure returns (uint256) {
        uint8 x;
        assembly { x := 0x1ff }
        return uint256(x) + 1;
    }

    function encode() external pure returns (bytes memory) {
        uint8 x;
        assembly { x := 0x1ff }
        return abi.encode(x);
    }

    function copyBackToAssembly() external pure returns (uint256 raw) {
        uint8 x;
        assembly { x := 0x1ff }
        uint8 y = x;
        assembly { raw := y }
    }

    function returnBackToAssembly() external pure returns (uint256 raw) {
        uint8 x;
        assembly { x := 0x1ff }
        uint8 y = id(x);
        assembly { raw := y }
    }

    function returnValue() external pure returns (uint8 x) {
        assembly { x := 0x1ff }
    }

    function mappingKey() external returns (uint256) {
        m[0xff] = 7;
        uint8 x;
        assembly { x := 0x1ff }
        return m[x];
    }

    function addressCompare() external pure returns (bool) {
        address a;
        assembly { a := not(0) }
        return a == address(type(uint160).max);
    }

    function boolBranch() external pure returns (uint256) {
        bool b;
        assembly { b := 2 }
        return b ? 1 : 0;
    }
}
