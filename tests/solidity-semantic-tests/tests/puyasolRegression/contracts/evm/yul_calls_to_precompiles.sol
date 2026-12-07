// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// Yul staticcall and call to the precompiles with literal targets, through a Yul helper, with output windows shorter
// and longer than the result, and with operands folded from memory.
contract YulCallsToPrecompiles {
    function idc(uint256 x) external view returns (uint256 ok, uint256 n, uint256 r) {
        assembly { mstore(0x80, x) ok := staticcall(gas(), 4, 0x80, 0x20, 0xa0, 0x20) n := returndatasize() r := mload(0xa0) }
    }
    function idr(uint256 t, uint256 x) external view returns (uint256 ok, uint256 n, uint256 r) {
        assembly { mstore(0x80, x) mstore(0xa0, 0x5555) ok := staticcall(gas(), t, 0x80, 0x20, 0xa0, 0x20) n := returndatasize() r := mload(0xa0) }
    }
    function idf(uint256 x) external view returns (uint256 ok, uint256 r) {
        assembly { function c(t, v) -> o, w { mstore(0x80, v) o := staticcall(gas(), t, 0x80, 0x20, 0xa0, 0x20) w := mload(0xa0) } ok, r := c(4, x) }
    }
    function idf2(uint256 x) external view returns (uint256 r) {
        assembly { function c(t, v) -> w { mstore(0x80, v) mstore(0xa0, 0x7777) pop(staticcall(gas(), t, 0x80, 0x20, 0xa0, 0x20)) w := mload(0xa0) } r := xor(c(4, x), c(2, x)) }
    }
    function sha(uint256 x) external view returns (uint256 ok, bytes32 r) { assembly { mstore(0x80, x) ok := staticcall(gas(), 2, 0x80, 0x20, 0xa0, 0x20) r := mload(0xa0) } }
    function ecr(bytes32 h, uint256 v, bytes32 r, bytes32 s) external view returns (uint256 ok, uint256 n, uint256 a) {
        assembly { let p := 0x80 mstore(p, h) mstore(add(p, 0x20), v) mstore(add(p, 0x40), r) mstore(add(p, 0x60), s) mstore(0x100, 0x9999)
                   ok := staticcall(gas(), 1, p, 0x80, 0x100, 0x20) n := returndatasize() a := mload(0x100) }
    }
    function modexp(uint256 b, uint256 e, uint256 m) external view returns (uint256 ok, uint256 r) {
        assembly { let p := 0x80 mstore(p, 0x20) mstore(add(p, 0x20), 0x20) mstore(add(p, 0x40), 0x20) mstore(add(p, 0x60), b) mstore(add(p, 0x80), e) mstore(add(p, 0xa0), m)
                   ok := staticcall(gas(), 5, p, 0xc0, 0x200, 0x20) r := mload(0x200) }
    }
    function part(uint256 x, uint256 inl, uint256 outl) external view returns (uint256 a, uint256 b, uint256 c, uint256 n) {
        assembly { mstore(0x80, x) mstore(0xa0, not(x)) mstore(0x100, not(0)) mstore(0x120, not(0)) mstore(0x140, not(0))
                   pop(staticcall(gas(), 4, 0x80, inl, 0x100, outl)) a := mload(0x100) b := mload(0x120) c := mload(0x140) n := returndatasize() }
    }
    function callv(uint256 x) external returns (uint256 ok, uint256 r) {
        assembly { mstore(0x80, x) ok := call(gas(), 4, 0, 0x80, 0x20, 0xa0, 0x20) r := mload(0xa0) }
    }
    function nested(uint256 x) external view returns (uint256 r) {
        assembly { mstore(0x80, x) if iszero(staticcall(gas(), 4, 0x80, 0x20, 0xc0, 0x20)) { revert(0, 0) }
                   r := add(mload(0xc0), and(staticcall(gas(), 2, 0x80, 0x20, 0xe0, 0x20), 1)) r := xor(r, mload(0xe0)) }
    }
    function memfold(uint256 x) external view returns (uint256 r, bytes32 h) {
        assembly { mstore(0, 1) mstore(0x80, x) pop(staticcall(gas(), 4, 0x80, 0x20, 0, 0x20)) r := mload(0) h := keccak256(0, 0x20) }
    }
}
