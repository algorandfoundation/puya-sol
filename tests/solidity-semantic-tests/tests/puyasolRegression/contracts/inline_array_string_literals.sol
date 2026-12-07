// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

/// An inline array of string literals takes their common type, `string memory[N]`, and solc applies no UTF-8 rule
/// to its elements: `[hex"93ff", hex""]` is valid (LightInTheDark's constructor passes one to
/// abi.encodeWithSignature). puya-sol's conversion check rejected the non-UTF-8 element ("internal type-plumbing
/// error ... conversion solc says is ILLEGAL").
contract InlineArrayStringLiterals {
    function encoded() external pure returns (bytes memory) {
        return abi.encodeWithSignature("init(bytes[2])", [hex"93ff07", hex""]);
    }

    function lengths() external pure returns (uint256, uint256, bytes1) {
        string[2] memory s = [hex"93ff07", hex"41"];
        return (bytes(s[0]).length, bytes(s[1]).length, bytes(s[0])[1]);
    }

    function utf8() external pure returns (bytes memory) {
        return abi.encode(["abc", "de"]);
    }
}
