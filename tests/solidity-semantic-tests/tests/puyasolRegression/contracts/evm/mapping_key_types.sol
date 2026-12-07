// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// Mapping keys of every type (narrow signed and unsigned integers, bool, fixed bytes, enum, user-defined value types,
// address, contract, strings and bytes from calldata, memory, storage and literals, nested keys): each typed write is
// read back through sload of the slot computed by hand.
interface IX { function f() external; }
contract MappingKeyTypes {
    enum E { A, B, C }
    type U is uint64;
    type B4 is bytes4;
    mapping(uint8 => uint256) mu8;        // slot 0
    mapping(int8 => uint256) mi8;         // 1
    mapping(bool => uint256) mb;          // 2
    mapping(bytes4 => uint256) mb4;       // 3
    mapping(E => uint256) me;             // 4
    mapping(U => uint256) mU;             // 5
    mapping(address => uint256) ma;       // 6
    mapping(IX => uint256) mc;            // 7
    mapping(string => uint256) ms;        // 8
    mapping(bytes => uint256) mby;        // 9
    mapping(bytes32 => mapping(int256 => uint256)) mn; // 10
    mapping(B4 => uint256) mB4;           // 11
    mapping(uint256 => uint256[]) marr;   // 12
    string stKey;

    function raw(bytes32 slot) internal view returns (uint256 v) { assembly { v := sload(slot) } }
    function k32(bytes32 key, uint256 slot) internal pure returns (bytes32) { return keccak256(abi.encode(key, slot)); }
    function kdyn(bytes memory key, uint256 slot) internal pure returns (bytes32) { return keccak256(abi.encodePacked(key, slot)); }

    function t1(uint8 k, uint256 v) external returns (uint256, uint256) { mu8[k] = v; return (mu8[k], raw(k32(bytes32(uint256(k)), 0))); }
    function t2(int8 k, uint256 v) external returns (uint256, uint256, uint256) { mi8[k] = v; return (mi8[k], raw(k32(bytes32(uint256(int256(k))), 1)), mi8[-1]); }
    function t3(bool k, uint256 v) external returns (uint256, uint256) { mb[k] = v; return (mb[k], raw(k32(bytes32(uint256(k ? 1 : 0)), 2))); }
    function t4(bytes4 k, uint256 v) external returns (uint256, uint256) { mb4[k] = v; return (mb4[k], raw(k32(bytes32(k), 3))); }
    function t5(E k, uint256 v) external returns (uint256, uint256) { me[k] = v; return (me[k], raw(k32(bytes32(uint256(uint8(k))), 4))); }
    function t6(uint64 k, uint256 v) external returns (uint256, uint256) { mU[U.wrap(k)] = v; return (mU[U.wrap(k)], raw(k32(bytes32(uint256(k)), 5))); }
    function t7(address k, uint256 v) external returns (uint256, uint256, uint256) { ma[k] = v; mc[IX(k)] = v + 1; return (ma[k], raw(k32(bytes32(uint256(uint160(k))), 6)), raw(k32(bytes32(uint256(uint160(k))), 7))); }
    function t8(string calldata k, uint256 v) external returns (uint256, uint256, uint256, uint256) { ms[k] = v; string memory m = k; stKey = k; return (ms[m], ms[stKey], raw(kdyn(bytes(k), 8)), ms["abc"]); }
    function t9(bytes memory k, uint256 v) external returns (uint256, uint256, uint256) { mby[k] = v; return (mby[k], raw(kdyn(k, 9)), mby[hex"0102"]); }
    function t10(bytes32 a, int256 b, uint256 v) external returns (uint256, uint256) { mn[a][b] += v; mn[a][b]++; return (mn[a][b], raw(k32(bytes32(uint256(b)), uint256(k32(a, 10))))); }
    function t11(bytes4 k, uint256 v) external returns (uint256, uint256) { mB4[B4.wrap(k)] = v; return (mB4[B4.wrap(k)], raw(k32(bytes32(k), 11))); }
    function t12(uint256 k, uint256 v) external returns (uint256, uint256, uint256) { marr[k].push(v); marr[k].push(v + 1); bytes32 s = k32(bytes32(k), 12); return (marr[k].length, raw(s), raw(bytes32(uint256(keccak256(abi.encode(s))) + 1))); }
    function t13(uint256 v) external returns (uint256, uint256) { uint8 i = 3; mu8[i++] = v; mu8[++i] = v + 1; return (mu8[3], mu8[5]); }
    function t14(uint256 x) external returns (uint256) { mu8[uint8(x)] = 7; return mu8[uint8(x % 256)]; }
}
