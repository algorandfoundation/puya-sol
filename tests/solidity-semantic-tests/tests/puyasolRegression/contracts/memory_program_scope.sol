pragma solidity ^0.8.0;

library ProgramMemoryLib {
    function encode(uint256 value) internal pure returns (bytes memory) {
        uint256[] memory a = new uint256[](3);
        a[0] = value;
        a[1] = 17;
        a[2] = 29;
        return abi.encode(a);
    }
}

contract PlainMemoryProgram {
    function encode(uint256 value) external pure returns (bytes memory) {
        return ProgramMemoryLib.encode(value);
    }
}

contract ObservingMemoryProgram {
    function encode(uint256 value) external pure returns (bytes memory result, uint256 extent) {
        result = ProgramMemoryLib.encode(value);
        assembly {
            mstore(4096, value)
            extent := msize()
        }
    }
}

abstract contract ProgramMemoryBase {
    function change(uint256[] memory a) internal pure virtual;

    function values(uint256 value) external pure returns (uint256, uint256) {
        uint256[] memory a = new uint256[](2);
        a[0] = value;
        change(a);
        return (a[0], a[1]);
    }
}

contract TypedMemoryProgram is ProgramMemoryBase {
    function change(uint256[] memory a) internal pure override {
        a[1] = a[0] ^ 0x55;
    }
}

contract RawMemoryProgram is ProgramMemoryBase {
    function change(uint256[] memory a) internal pure override {
        assembly { mstore(add(a, 64), xor(mload(add(a, 32)), 0xaa)) }
    }
}
