// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// Assembly reads and writes of Solidity locals of narrow, signed, bool, fixed-bytes, address and enum types, of memory
// and calldata references, and Yul comparisons used as operands of every builtin.
contract YulAccessToSolidityVariables {
    enum E { A, B, C }
    struct P { uint256 x; uint256 y; }
    function narrow(uint256 x) external pure returns (uint8 r, uint256 raw) { uint8 v; assembly { v := x raw := v } r = v; }
    function signedLocal(int8 x) external pure returns (uint256 raw, int256 y) { assembly { raw := x } y = x; }
    function boolLocal(uint256 x) external pure returns (bool b, uint256 raw) { assembly { b := x raw := b } }
    function bytes4Local(bytes4 x) external pure returns (uint256 raw, bytes4 y) { assembly { raw := x } y = x; }
    function setBytes4(uint256 w) external pure returns (bytes4 y, uint256 raw) { assembly { y := w raw := y } }
    function addrLocal(address a) external pure returns (uint256 raw) { assembly { raw := a } }
    function setAddr(uint256 w) external pure returns (address a, uint256 raw) { assembly { a := w raw := a } }
    function setEnum(uint256 w) external pure returns (uint256 raw) { E e; assembly { e := w raw := e } }
    function enumRead(uint256 w) external pure returns (E e) { assembly { e := w } }
    function int256Local(int256 x) external pure returns (uint256 raw, int256 y) { assembly { raw := x y := sub(0, x) } }
    function int16Set(uint256 w) external pure returns (int16 v, uint256 raw, int256 wide) { assembly { v := w raw := v } wide = v; }
    function multiBlock(uint256 x) external pure returns (uint256 r) { uint256 t; assembly { t := add(x, 1) } t *= 2; assembly { r := add(t, 1) } }
    function copyKeep() external pure returns (uint256 raw, uint8 w2) { uint8 v; assembly { v := 0x1ff } uint8 w = v; assembly { raw := w } w2 = w; }
    function arrPtr() external pure returns (uint256 r, uint256 n, uint256 z) {
        uint256[] memory a = new uint256[](2); a[0] = 5;
        assembly { r := mload(add(a, 0x20)) n := mload(a) a := mload(0x40) mstore(a, 1) mstore(add(a, 0x20), 42) mstore(0x40, add(a, 0x40)) }
        z = a[0] * 10 + a.length;
    }
    function bytesPtr() external pure returns (uint256 r, uint256 l, uint256 l2, bytes32 h) {
        bytes memory b = hex"010203";
        assembly { r := mload(add(b, 32)) l := mload(b) mstore(b, 2) }
        l2 = b.length; h = keccak256(b);
    }
    function cdb(bytes calldata d, uint256 k) external pure returns (uint256 o, uint256 l, uint256 w, bytes32 h) {
        assembly { o := d.offset l := d.length w := calldataload(d.offset) d.offset := add(d.offset, k) d.length := sub(d.length, k) }
        h = keccak256(d);
    }
    function sc(P calldata p, uint256[2] calldata q) external pure returns (uint256 o, uint256 w, uint256 qo, uint256 qw) {
        assembly { o := p w := calldataload(add(p, 0x20)) qo := q qw := calldataload(add(q, 0x20)) }
    }
    function cda(uint256[] calldata xs) external pure returns (uint256 o, uint256 l, uint256 s) {
        assembly { o := xs.offset l := xs.length for { let i := 0 } lt(i, xs.length) { i := add(i, 1) } { s := add(s, calldataload(add(xs.offset, mul(i, 0x20)))) } }
    }
    function typedA(uint256 a, uint256 b) external view returns (uint256 r) {
        assembly {
            r := add(lt(a, b), 1)
            r := add(mul(r, 3), mul(gt(a, b), a))
            r := xor(r, byte(31, lt(a, b)))
            r := xor(r, not(lt(a, b)))
            r := add(r, shl(1, lt(a, b)))
            r := xor(r, sub(0, lt(a, b)))
            r := add(r, signextend(0, eq(a, a)))
            r := add(r, and(lt(a, b), 1))
            r := add(r, or(iszero(a), 2))
            r := add(r, xor(lt(a, b), gt(a, b)))
            r := add(r, iszero(lt(a, b)))
            r := add(r, eq(lt(a, b), 1))
            r := add(r, sar(1, iszero(a)))
            r := xor(r, sdiv(lt(a, b), not(0)))
            r := add(r, exp(2, lt(a, b)))
            r := add(r, exp(lt(a, b), 2))
            r := add(r, addmod(lt(a, b), 1, 2))
            r := add(r, sub(calldatasize(), 4))
            r := xor(r, mul(calldatasize(), not(0)))
            r := add(r, shl(calldatasize(), 1))
            r := add(r, byte(sub(calldatasize(), 37), a))
            r := xor(r, signextend(returndatasize(), a))
            r := xor(r, not(returndatasize()))
            r := xor(r, sdiv(calldatasize(), not(0)))
            r := add(r, lt(returndatasize(), a))
            r := add(r, slt(calldatasize(), a))
            r := add(r, exp(calldatasize(), 2))
            r := add(r, mod(a, calldatasize()))
            r := add(r, div(b, lt(a, b)))
            r := add(r, smod(a, iszero(b)))
            r := add(r, mulmod(a, b, calldatasize()))
            mstore(0, lt(a, b)) mstore(0x20, calldatasize())
            r := xor(r, keccak256(0, 0x40))
            r := add(r, mload(mul(0x20, lt(a, b))))
            mstore8(0, gt(a, b))
            r := add(r, mload(0))
            r := add(r, iszero(calldatasize()))
            r := add(r, eq(calldatasize(), 68))
            r := add(r, gt(calldatasize(), lt(a, b)))
            r := add(r, sload(lt(a, b)))
            r := add(r, tload(calldatasize()))
            r := add(r, calldataload(returndatasize()))
            r := add(r, mload(lt(a, b)))
            r := add(r, keccak256(lt(a, b), eq(a, a)))
        }
    }
    function typedB(uint256 a, uint256 b) external pure returns (uint256 r) { assembly { r := calldataload(lt(a, b)) } }
    function typedC(uint256 a, uint256 b) external pure returns (uint256 r) { assembly { calldatacopy(0, lt(a, b), 0x20) r := mload(0) } }
    function typedD(uint256 a, uint256 b) external pure returns (uint256 r) { assembly { r := calldataload(iszero(a)) b := b } }
}
