// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

// Solar CODEGEN-011, the reference: the same functions under the default ABI coder v2, which rejects dirty
// arguments.
contract AbiCoderV2Reference {
    function flag(bool b) external pure returns (uint256) { return b ? 1 : 0; }
    function narrow(uint8 x) external pure returns (uint256) { return x; }
}
