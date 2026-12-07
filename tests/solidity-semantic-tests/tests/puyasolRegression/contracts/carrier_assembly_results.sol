// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// Functions whose body is a private carrier, the method their ABI entry forwards to: under ARC-4 every non-payable
// function, under both profiles a function that reads calldata in assembly. Assembly in the body writes their named
// results. internally() calls them from Solidity.
contract CarrierAssemblyResults {
    enum E { A, B, C }
    modifier passes() { _; }

    function one(uint256 word) public pure returns (E e) {
        assembly { e := word }
    }
    function two(uint256 word) public pure returns (E e, uint256 x) {
        assembly { e := word }
        x = 1;
    }
    function oneMod(uint256 word) public pure passes returns (E e) {
        assembly { e := word }
    }
    function small(uint256 word) public pure returns (uint8 r) {
        assembly { r := word }
    }
    function fromCalldata(uint256 word) external pure returns (E e) {
        word;
        assembly { e := calldataload(4) }
    }
    function internally(uint256 word) external pure returns (uint256) {
        (E b, uint256 x) = two(word);
        return uint256(one(word)) * 1000 + uint256(b) * 100 + x * 10 + uint256(oneMod(word)) + small(word);
    }
}
