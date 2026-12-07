// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// The getter of a public constant returns the constant's initializer. Each initializer here has statements of its
// own to run before its value exists: an encoding into memory, the operand of a hash, a concatenation.
contract PublicConstantGetter {
    string constant SIGNATURE = "transferFrom(address,address,uint256)";
    string constant ARGUMENT = "abc";
    bytes32 constant FIRST = keccak256("Permit(address owner)");
    bytes32 constant SECOND = keccak256("name");

    bytes public constant viaSignature = abi.encodeWithSignature(SIGNATURE, ARGUMENT);
    bytes public constant viaPacked = abi.encodePacked(SIGNATURE, ARGUMENT);
    bytes32 public constant hashOfPacked = keccak256(abi.encodePacked(SIGNATURE, ARGUMENT));
    bytes32 public constant hashOfWords = keccak256(abi.encode(FIRST, SECOND));
    bytes32 public constant hashOfLiterals = keccak256(abi.encodePacked("a", "b"));
    bytes32 public constant hashOfBytes = keccak256(bytes(ARGUMENT));
    string public constant joined = string(abi.encodePacked("a", "b"));
    string public constant concatenated = string.concat(ARGUMENT, "-", ARGUMENT);
    // A getter whose value needs no statement.
    bytes32 public constant hashOfLiteral = keccak256("abc");
    // The storage getter built after the constants' getters.
    uint256 public stored = 5;
}
