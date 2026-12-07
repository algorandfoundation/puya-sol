// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

/// ARC4 bool arguments validate the raw byte (0x00/0x80) and bool
/// arrays their padding bits, as EVM ABI v2 rejects a bool word other than 0/1.
/// A bool user-defined value type validates as bool.
type Flag is bool;

contract BoolArgs {
    mapping(bool => uint256) public byFlag;

    constructor() {
        byFlag[true] = 7;
    }

    function b(bool x) external pure returns (uint256) {
        return x ? 1 : 0;
    }

    function two(uint8 a, bool x) external pure returns (uint256) {
        return x ? a : 0;
    }

    function bfix(bool[3] calldata x) external pure returns (uint256) {
        return (x[0] ? 4 : 0) + (x[1] ? 2 : 0) + (x[2] ? 1 : 0);
    }

    function bdyn(bool[] calldata x) external pure returns (uint256) {
        return x.length;
    }

    function ffix(Flag[3] calldata x) external pure returns (uint256) {
        return (Flag.unwrap(x[0]) ? 4 : 0) + (Flag.unwrap(x[1]) ? 2 : 0) + (Flag.unwrap(x[2]) ? 1 : 0);
    }

    function fdyn(Flag[] calldata x) external pure returns (uint256) {
        return x.length;
    }

    bool[3][] private storedBools;
    Flag[3][] private storedFlags;

    function storeBools(bool[3] calldata x) external returns (uint256) {
        storedBools.push(x);
        bool[3] memory y = storedBools[storedBools.length - 1];
        return (y[0] ? 4 : 0) + (y[1] ? 2 : 0) + (y[2] ? 1 : 0);
    }

    function storeFlags(Flag[3] calldata x) external returns (uint256) {
        storedFlags.push(x);
        Flag[3] memory y = storedFlags[storedFlags.length - 1];
        return (Flag.unwrap(y[0]) ? 4 : 0) + (Flag.unwrap(y[1]) ? 2 : 0) + (Flag.unwrap(y[2]) ? 1 : 0);
    }
}
