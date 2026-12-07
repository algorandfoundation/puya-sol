// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// Explicit conversions: integer narrowing, widening and sign changes, integers and fixed bytes, addresses and
// contracts, enum range checks, bytes and strings to fixed bytes, user-defined value types.
interface IFoo { function foo() external view returns (uint256); }
type U128 is uint128;
type I8 is int8;
type B4 is bytes4;
type AD is address;
type BL is bool;
contract ExplicitConversionEdges {
    enum E { A, B, C }
    function u(uint256 a) external pure returns (uint8, uint16, uint64, uint72, uint128, uint248, uint256) {
        return (uint8(a), uint16(a), uint64(a), uint72(a), uint128(a), uint248(a), uint256(uint8(a)));
    }
    function uWiden(uint8 a, uint64 b, uint72 c) external pure returns (uint256, uint128, uint72, uint16, uint256, uint64) {
        return (uint256(a), uint128(b), uint72(b), uint16(a), uint256(c), uint64(c));
    }
    function i(int256 a) external pure returns (int8, int16, int64, int72, int128, int248, int256) {
        return (int8(a), int16(a), int64(a), int72(a), int128(a), int248(a), int256(int8(a)));
    }
    function iWiden(int8 a, int64 b, int72 c) external pure returns (int256, int128, int72, int16, int256, int64) {
        return (int256(a), int128(b), int72(b), int16(a), int256(c), int64(c));
    }
    function ui(uint256 a, int256 s) external pure returns (int256, uint256, uint8, int8, uint64, int64, uint128, int128) {
        return (int256(a), uint256(s), uint8(int8(s)), int8(uint8(a)), uint64(int64(s)), int64(uint64(a)), uint128(int128(s)), int128(uint128(a)));
    }
    function ub(uint256 a) external pure returns (bytes4, bytes32, bytes1, bytes8, bytes5, bytes20, bytes9) {
        return (bytes4(uint32(a)), bytes32(a), bytes1(uint8(a)), bytes8(uint64(a)), bytes5(uint40(a)), bytes20(uint160(a)), bytes9(uint72(a)));
    }
    function bu(bytes32 b) external pure returns (uint32, uint256, uint8, uint64, uint40, uint160, uint72) {
        return (uint32(bytes4(b)), uint256(b), uint8(bytes1(b)), uint64(bytes8(b)), uint40(bytes5(b)), uint160(bytes20(b)), uint72(bytes9(b)));
    }
    function bb(bytes32 b) external pure returns (bytes2, bytes4, bytes32, bytes1, bytes16, bytes31, bytes32, bytes8) {
        bytes4 b4 = bytes4(b);
        return (bytes2(b4), bytes4(bytes2(b4)), bytes32(bytes1(b)), bytes1(b), bytes16(b), bytes31(b), bytes32(bytes31(b)), bytes8(bytes16(b)));
    }
    function ad(address a, uint256 x, bytes32 b) external pure returns (address, uint160, bytes20, address, uint256, address, address, bytes32, bytes32) {
        return (address(uint160(x)), uint160(a), bytes20(a), address(bytes20(b)), uint256(uint160(a)), address(uint160(uint256(b))), payable(a),
            bytes32(bytes20(a)), bytes32(uint256(uint160(a))));
    }
    function ct(address a) external pure returns (address, address, address) {
        IFoo f = IFoo(a);
        return (address(f), address(IFoo(address(f))), address(ExplicitConversionEdges(a)));
    }
    function en(uint256 x) external pure returns (E, uint8, uint256) { E e = E(x); return (e, uint8(e), uint256(e)); }
    function en8(uint8 x) external pure returns (E) { return E(x); }
    function enDiscard(uint256 x) external pure returns (uint256) { E(x); return 7; }
    function bs(bytes memory d) external pure returns (string memory, bytes32, bytes32) {
        string memory s = string(d);
        return (s, keccak256(bytes(s)), keccak256(d));
    }
    function bn(bytes memory d) external pure returns (bytes32, bytes4, bytes1, bytes16) {
        return (bytes32(d), bytes4(d), bytes1(d), bytes16(d));
    }
    function bnCd(bytes calldata d) external pure returns (bytes32, bytes4, bytes4, bytes2) {
        return (bytes32(d), bytes4(d), bytes4(d[1:5]), bytes2(d[2:]));
    }
    function lit() external pure returns (bytes4, bytes4, bytes32, bytes1, bytes2, bytes4, uint8, int8, uint256, address, address) {
        return (bytes4(0x12345678), bytes4("ab"), bytes32("hello"), bytes1(0x01), bytes2(hex"0102"), bytes4(0), uint8(255), int8(-128), uint256(2**255),
            address(0), address(uint160(0xdead)));
    }
    function udvt(uint256 a, int256 s, bytes32 b, address x, bool f) external pure returns (uint128, int8, bytes4, address, bool, uint128, int256) {
        U128 w = U128.wrap(uint128(a));
        I8 n = I8.wrap(int8(s));
        B4 q = B4.wrap(bytes4(b));
        AD z = AD.wrap(x);
        BL t = BL.wrap(f);
        return (U128.unwrap(w), I8.unwrap(n), B4.unwrap(q), AD.unwrap(z), BL.unwrap(t), U128.unwrap(U128.wrap(uint8(a))), int256(I8.unwrap(I8.wrap(int8(s)))));
    }
    function boolc(bool b) external pure returns (bool) { return bool(b); }
    function chain(uint256 a) external pure returns (int256, uint256, bytes32) {
        return (int256(int8(uint8(a))), uint256(uint64(uint72(a))), bytes32(bytes4(uint32(uint64(a)))));
    }
    function signNarrowWiden(int256 s) external pure returns (int16, int256, uint256, int128) {
        int8 t = int8(s);
        return (int16(t), int256(int16(t)) * 3, uint256(int256(t)), int128(int64(s)) - 1);
    }
}
