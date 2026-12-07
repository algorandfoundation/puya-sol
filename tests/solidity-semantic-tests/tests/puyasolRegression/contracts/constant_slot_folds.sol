// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;
// Constant slots from keccak256 of hex and string-constant preimages,
// ERC-1967 casts, and Yul `add(CONST, 1)` inside a re-pointed struct.
contract ConstantSlotFolds {
    bytes32 constant IMPL = bytes32(uint256(keccak256("eip1967.proxy.implementation")) - 1);
    string constant NAME = "my.base";
    bytes32 constant NAMED = keccak256(bytes(NAME));
    bytes32 constant HEXS = keccak256(hex"c0ffee");
    uint256 constant BASEN = 0x1234567890abcdef1234567890abcdef1234567890abcdef1234567890abcdef;
    struct Pair { uint256 a; uint256 b; }

    function pairAt(bytes32 s) internal pure returns (Pair storage p) { assembly { p.slot := s } }

    // Typed access at the ERC-1967 slot (assembly on a local slot would be raw).
    function setImpl(uint256 v) external { pairAt(IMPL).a = v; }
    function getImpl() external view returns (uint256) { return pairAt(IMPL).a; }
    // Typed writes through a re-pointed struct; assembly on word 1 via add(CONST, 1).
    function setPair(uint256 a, uint256 b) external { Pair storage p = pairAt(bytes32(BASEN)); p.a = a; p.b = b; }
    function readB() external view returns (uint256 v) { assembly { v := sload(add(BASEN, 1)) } }
    function writeB(uint256 v) external { assembly { sstore(add(BASEN, 1), v) } }
    function typedB() external view returns (uint256) { return pairAt(bytes32(BASEN)).b; }
    function named(uint256 a) external returns (uint256) { Pair storage p = pairAt(NAMED); p.a += a; return p.a; }
    function hexNamed(uint256 b) external returns (uint256) { Pair storage p = pairAt(HEXS); p.b += b; return p.b; }
}

// `add(CONST, k)` outside every typed object: the program keeps anchor boxes.
contract ConstantSlotAnchored {
    uint256 constant AREA = 0xfeedfacefeedfacefeedfacefeedfacefeedfacefeedfacefeedfacefeedface;
    mapping(uint256 => uint256) sums;
    uint256[] items;

    function put(uint256 k, uint256 v) external {
        sums[k] += v;
        items.push(v);
        assembly { sstore(add(AREA, 2), add(sload(add(AREA, 2)), v)) }
    }
    function total() external view returns (uint256 t) { assembly { t := sload(add(AREA, 2)) } }
    function item(uint256 k, uint256 i) external view returns (uint256, uint256) { return (sums[k], items[i]); }
}
