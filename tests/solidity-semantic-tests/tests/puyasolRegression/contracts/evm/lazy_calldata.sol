// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

/// EVM profile: solc validates `calldata` parameters lazily (on access), not at entry.
contract LazyCalldata {
    enum E { A, B, C }
    struct D { bool b; E e; bytes d; }

    event Ev(bool[] x);
    bool[] st;

    function boNever(bool[] calldata) external pure returns (uint) { return 7; }
    function boLen(bool[] calldata x) external pure returns (uint) { return x.length; }
    function boAt(bool[] calldata x, uint i) external pure returns (uint) { return x[i] ? 11 : 10; }
    function boSlice(bool[] calldata x, uint a, uint b) external pure returns (uint) { bool[] calldata s = x[a:b]; return s.length; }
    function boSliceAt(bool[] calldata x, uint a, uint b, uint i) external pure returns (uint) { return x[a:b][i] ? 11 : 10; }
    function boCopy(bool[] calldata x) external pure returns (uint) { bool[] memory m = x; return m.length + 100; }
    function boEnc(bool[] calldata x) external pure returns (uint) { return abi.encode(x).length; }
    function boExt(bool[] calldata x) external view returns (uint) { return this.boLen(x) + 200; }
    function boExtInt(bool[] calldata x, uint i) external view returns (uint) { return this.boInt(x, i) + 200; }
    function boInt(bool[] calldata x, uint i) external pure returns (uint) { return atI(x, i); }
    function atI(bool[] calldata x, uint i) internal pure returns (uint) { return x[i] ? 11 : 10; }
    function boEmit(bool[] calldata x) external returns (uint) { emit Ev(x); return 7; }
    function boStore(bool[] calldata x) external returns (uint) { st = x; return st.length + 300; }
    function u8At(uint8[] calldata x, uint i) external pure returns (uint) { return x[i]; }
    function eAt(E[] calldata x, uint i) external pure returns (uint) { return uint(x[i]); }
    function addrAt(address[] calldata x, uint i) external pure returns (uint) { return uint160(x[i]); }
    function nInLen(uint256[][] calldata x, uint i) external pure returns (uint) { return x[i].length; }
    function nAt(uint256[][] calldata x, uint i, uint j) external pure returns (uint) { return x[i][j]; }
    function dB(D calldata s) external pure returns (uint) { return s.b ? 11 : 10; }
    function dE(D calldata s) external pure returns (uint) { return uint(s.e); }
    function dDLen(D calldata s) external pure returns (uint) { return s.d.length; }
    function s3At(uint8[3] calldata x, uint i) external pure returns (uint) { return x[i]; }
    function s3Tail(uint i, uint8[3] calldata) external pure returns (uint) { return i + 1; }
}
