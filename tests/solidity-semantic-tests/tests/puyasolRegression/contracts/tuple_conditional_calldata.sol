// SPDX-License-Identifier: MIT
pragma solidity ^0.8.26;

// A conditional between two tuples with a component in calldata.

struct Pair { uint256 a; uint256 b; }

contract TupleConditionalCalldata {
    // The components are values: nothing in these functions reads calldata coordinates.
    function declared(bytes calldata data, bool c) external pure returns (uint256, uint256, bytes32) {
        (uint256 x, bytes memory r) = c ? (uint256(0), data[1:]) : (uint256(1), data[2:]);
        return (x, r.length, keccak256(r));
    }
    function wholeParameters(bytes calldata a, bytes calldata b, bool c) external pure returns (uint256, bytes32) {
        (uint256 x, bytes memory r) = c ? (uint256(0), a) : (uint256(1), b);
        return (x, keccak256(r));
    }
    function calldataTarget(bytes calldata data, bool c) external pure returns (uint256, uint256, bytes1) {
        (uint256 x, bytes calldata r) = c ? (uint256(0), data[1:]) : (uint256(1), data[2:]);
        return (x, r.length, r[0]);
    }
    function arraySlices(uint256[] calldata xs, bool c) external pure returns (uint256, uint256, uint256) {
        (uint256 n, uint256[] memory r) = c ? (uint256(0), xs[1:]) : (uint256(1), xs[2:]);
        return (n, r.length, r[0]);
    }
    function assigned(bytes calldata data, bool c) external pure returns (uint256, uint256, bytes32) {
        uint256 x;
        bytes memory r;
        (x, r) = c ? (uint256(0), data[1:]) : (uint256(1), data[2:]);
        return (x, r.length, keccak256(r));
    }
    function returned(bytes calldata data, bool c) external pure returns (uint256, bytes memory) {
        return c ? (uint256(0), data[1:]) : (uint256(1), data[2:]);
    }
    function nestedConditional(bytes calldata data, bool c, bool d) external pure returns (uint256, uint256) {
        (uint256 x, bytes memory r) = c ? (uint256(0), d ? data[1:] : data[3:]) : (uint256(1), data[2:]);
        return (x, r.length);
    }
    function threeComponents(bytes calldata data, string calldata text, bool c)
        external pure returns (uint256, bytes32, bytes32)
    {
        (uint256 x, bytes memory r, string memory s) = c ? (uint256(0), data[1:], text) : (uint256(1), data, text);
        return (x, keccak256(r), keccak256(bytes(s)));
    }
    function structs(Pair calldata p, Pair calldata q, bool c) external pure returns (uint256, uint256, uint256) {
        (uint256 x, Pair memory r) = c ? (uint256(0), p) : (uint256(1), q);
        return (x, r.a, r.b);
    }
    function innerTuple(bytes calldata data, bool c) external pure returns (uint256, uint256, uint256) {
        uint256 x;
        uint256 y;
        bytes memory r;
        (x, (y, r)) = c ? (uint256(0), (uint256(5), data[1:])) : (uint256(1), (uint256(6), data[2:]));
        return (x, y, r.length);
    }

    // The components are calldata references: the assembly reads a coordinate.
    function withCoordinates(bytes calldata data, bool c) external pure returns (uint256, uint256, bytes1) {
        (uint256 x, bytes calldata r) = c ? (uint256(0), data[1:]) : (uint256(1), data[2:]);
        uint256 length;
        assembly { length := r.length }
        return (x, length, r[0]);
    }
    function withCoordinatesToMemory(bytes calldata data, bool c) external pure returns (uint256, uint256, bytes32) {
        uint256 length;
        assembly { length := data.length }
        (uint256 x, bytes memory r) = c ? (uint256(0), data[1:]) : (uint256(1), data[2:]);
        return (x + length, r.length, keccak256(r));
    }
}
