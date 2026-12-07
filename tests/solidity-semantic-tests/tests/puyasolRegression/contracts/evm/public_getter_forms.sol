// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// Generated getters: constants of twelve types, immutables, a struct with a nested struct and dynamic members, arrays
// of structs, mappings to structs, string, bytes, enum and user-defined keys, nested arrays, out-of-range indexes and
// keys.
contract PublicGetterForms {
    enum E { A, B, C }
    type U is uint64;
    struct Inner { uint128 x; int64 y; }
    struct Outer { uint256 a; Inner inner; uint256[] arr; mapping(uint256 => uint256) m; bytes data; string name; bool flag; E e; address owner; }
    struct One { uint256[] hidden; uint8 only; }

    uint8 public constant C8 = 5;
    int8 public constant CNEG = -3;
    string public constant CS = "abc";
    bytes public constant CB = hex"0102ff";
    bytes4 public constant CSEL = 0x12345678;
    bytes32 public constant CHASH = keccak256("x");
    uint256 public constant CEXPR = 2**200 + 1;
    bool public constant CT = true;
    E public constant CE = E.C;
    address public constant CADDR = address(0x1234);
    U public constant CU = U.wrap(9);
    int256 public constant CMIN = type(int256).min;
    uint256 public immutable IM;
    int16 public immutable IMNEG;
    E public immutable IME;
    bytes3 public immutable IMB;

    Outer public o;
    Outer[] public os;
    mapping(uint256 => Outer) public mo;
    mapping(address => mapping(bytes32 => Inner)) public nested;
    mapping(string => uint256) public byName;
    mapping(bytes => int8) public byBytes;
    mapping(E => bool) public byEnum;
    mapping(U => uint16) public byU;
    One public one;
    uint256[3][] public matrix;
    uint8[] public bytesArr;
    bytes public blob;
    string public str;
    int24 public narrow;
    E public en;
    U public udvt;
    PublicGetterForms public self;

    constructor() { IM = 42; IMNEG = -7; IME = E.B; IMB = 0xaabbcc; }
    function init() public {
        o.a = 7; o.inner = Inner(8, -9); o.arr.push(1); o.m[1] = 2; o.data = hex"dead"; o.name = "nm"; o.flag = true; o.e = E.B; o.owner = address(0xBEEF);
        os.push(); os[0].a = 70; os[0].inner = Inner(80, -90); os[0].data = hex"01"; os[0].name = "zero"; os[0].e = E.C;
        Outer storage p = mo[5]; p.a = 500; p.inner.y = -1; p.name = "five";
        nested[address(0x11)][bytes32(uint256(2))] = Inner(3, -4);
        byName["k"] = 9; byBytes[hex"00ff"] = -5; byEnum[E.C] = true; byU[U.wrap(3)] = 65535;
        one.only = 200; one.hidden.push(1);
        matrix.push([uint256(1), 2, 3]); matrix.push([uint256(4), 5, 6]);
        bytesArr.push(250); bytesArr.push(1);
        blob = hex"0102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f2021";
        str = "hello";
        narrow = -8388608; en = E.C; udvt = U.wrap(18446744073709551615);
    }
}
