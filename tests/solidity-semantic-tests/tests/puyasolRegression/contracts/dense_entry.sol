// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

/// Runtime-indexed words of declared objects enter their dense page directly when every declared object lies in the
/// dense region (the mapping keeps the generic ladder in the program); an object crossing the limit keeps the ladder.
contract DenseEntry {
    struct S { uint256 a; uint128 b; uint128 c; }
    mapping(uint256 => uint256) public m;
    uint8[40] packed;
    uint256[6] words;
    S[3] items;

    function setPacked(uint256 i, uint8 v) external { packed[i] = v; }
    function getPacked(uint256 i) external view returns (uint8) { return packed[i]; }
    function setWord(uint256 i, uint256 v) external { words[i] = v; }
    function getWord(uint256 i) external view returns (uint256) { return words[i]; }
    function setItem(uint256 i, uint256 a, uint128 b, uint128 c) external { items[i] = S(a, b, c); }
    function getItem(uint256 i) external view returns (uint256, uint128, uint128) {
        S storage s = items[i];
        return (s.a, s.b, s.c);
    }
    function sumWords() external view returns (uint256 s) { for (uint256 i = 0; i < 6; i++) s += words[i]; }
    function setM(uint256 k, uint256 v) external { m[k] = v; }
}

contract DenseCross {
    mapping(uint256 => uint256) public m;
    uint256[70000] big;

    function set(uint256 i, uint256 v) external { big[i] = v; }
    function get(uint256 i) external view returns (uint256) { return big[i]; }
}
