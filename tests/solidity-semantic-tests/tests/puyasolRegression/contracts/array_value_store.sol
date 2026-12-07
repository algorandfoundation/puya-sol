// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// An array that arrives as one value (an argument) assigned to storage: elements of one whole word (uint256,
// bytes32, int256), of two words (uint256[2]), packed elements (uint64), a fixed array, at several lengths, over a
// longer and over a shorter destination. The guards around the arrays must not change.
contract ArrayValueStore {
    uint256 public before = type(uint256).max;
    uint256[] public words;
    uint256 public between = type(uint256).max;
    bytes32[] public hashes;
    int256[] public signed;
    uint256[2][] public pairs;
    uint64[] public quads;
    uint256[16] public sixteen;
    bytes32[6] public six;
    address[] public holders;
    address[5] public owners;
    uint256 public afterwards = type(uint256).max;
    mapping(uint256 => uint256[]) public keyed;

    function storeWords(uint256[] calldata a) external { words = a; }
    function storeHashes(bytes32[] calldata a) external { hashes = a; }
    function storeSigned(int256[] calldata a) external { signed = a; }
    function storePairs(uint256[2][] calldata a) external { pairs = a; }
    function storeQuads(uint64[] calldata a) external { quads = a; }
    function storeKeyed(uint256 key, uint256[] calldata a) external { keyed[key] = a; }
    function storeFixed(uint256[16] calldata a, bytes32[6] calldata b) external { sixteen = a; six = b; }
    function storeAccounts(address[] calldata a, address[5] calldata b) external { holders = a; owners = b; }

    function lengths(uint256 key) external view returns (uint256, uint256, uint256, uint256, uint256, uint256) {
        return (words.length, hashes.length, signed.length, pairs.length, quads.length, keyed[key].length);
    }

    /// One hash over the hash of each array as stored and the guards (all ones while untouched).
    function digest(uint256 key) external view returns (bytes32) {
        return keccak256(abi.encode(keccak256(abi.encode(words)), keccak256(abi.encode(hashes)),
            keccak256(abi.encode(signed)), keccak256(abi.encode(pairs)), keccak256(abi.encode(quads)),
            keccak256(abi.encode(keyed[key])), keccak256(abi.encode(sixteen)), keccak256(abi.encode(six)),
            before & between & afterwards));
    }

    /// The word `i` places after the first data word of `words`: zero past the length, also after a shrink.
    function rawWord(uint256 i) external view returns (uint256 word) {
        uint256 slot;
        assembly { slot := words.slot }
        bytes32 base = keccak256(abi.encode(slot));
        assembly { word := sload(add(base, i)) }
    }
}
