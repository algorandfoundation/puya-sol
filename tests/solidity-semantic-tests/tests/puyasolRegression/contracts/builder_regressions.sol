// SPDX-License-Identifier: MIT
pragma solidity ^0.8.24;

// Builder regressions.

// Yul return() ends the call from internal library, free and
// internal functions; the bytes answer as the executing method.
library HaltLib {
    function h(uint256 x) internal pure returns (uint256) { assembly { mstore(0, mul(x, 3)) return(0, 0x20) } }
}

function freeHalt(uint256 x) pure returns (uint256) {
    assembly { mstore(0, mul(x, 7)) return(0, 0x20) }
}

contract InternalHalts {
    uint256 public counter;
    function libHalt(uint256 v) external pure returns (uint256) { return HaltLib.h(v) + 1; }
    function freeHaltState(uint256 v) external returns (uint256) { uint256 r = freeHalt(v); counter = 9; return r + 1; }
    function narrowEntry() external pure returns (uint8) { return uint8(HaltLib.h(5) + 1); }
    function g2() internal pure returns (uint256) { assembly { mstore(0, 11) mstore(0x20, 22) return(0, 0x40) } }
    function pairViaInternal() external pure returns (uint256, uint256) { g2(); return (5, 6); }
    function gBool() internal pure returns (bool) { assembly { mstore(0, 2) return(0, 0x20) } }
    function boolFromInternal() external pure returns (uint256) { gBool(); return 1; }
}

// A public function's Yul return reached from fallback() ends the call.
contract FallbackHalt {
    uint256 public later;
    function pub(uint256 x) public pure returns (uint256) { assembly { mstore(0, x) return(0, 0x20) } }
    fallback() external { pub(3); later = 1; }
}

// slot-parameter constants reached through a bound call, a modifier and
// a virtual declaration keep typed and Yul storage on one model.
struct Cell { uint256 a; uint256 b; }
library Slots {
    function at(uint256 base, uint256 tag) internal pure returns (Cell storage c) {
        tag;
        assembly { c.slot := base }
    }
}
uint256 constant BASE = 0x6c1b0e3c1a2d4f5e8a9b7c6d5e4f3a2b1c0d9e8f7a6b5c4d3e2f1a0b9c8d7e00;

contract BoundSlot {
    using Slots for uint256;
    function write() external { Cell storage c = BASE.at(7); c.a = 4; c.b = 5; }
    function readAsm() external view returns (uint256 v, uint256 w) { assembly { v := sload(BASE) w := sload(add(BASE, 1)) } }
}

contract ModSlot {
    modifier fill() { Cell storage c = Slots.at(BASE, 7); c.a = 4; c.b = 5; _; }
    function write() external fill {}
    function readAsm() external view returns (uint256 v, uint256 w) { assembly { v := sload(BASE) w := sload(add(BASE, 1)) } }
}

abstract contract VirtBase {
    function at(uint256 base) internal virtual returns (Cell storage c);
    function write() external { Cell storage c = at(BASE); c.a = 4; c.b = 5; }
    function readAsm() external view returns (uint256 v, uint256 w) { assembly { v := sload(BASE) w := sload(add(BASE, 1)) } }
}
contract VirtSlot is VirtBase {
    function at(uint256 base) internal pure override returns (Cell storage c) { assembly { c.slot := base } }
}

// storage paths evaluate the base key/index before a later index's effects.
contract KeyOrder {
    uint256 t;
    struct S { uint256[] arr; mapping(uint256 => uint256) inner; }
    mapping(uint256 => mapping(uint256 => uint256)) mm;
    mapping(uint256 => uint256[3]) mf;
    mapping(uint256 => bytes) mb;
    mapping(uint256 => S) ms;
    mapping(address => mapping(address => uint256)) allowance;
    uint256[][] a2;
    uint256[3][3] f2;
    function f(uint256 k, uint256 r) internal returns (uint256) { t = t * 10 + k; return r; }
    function fa(uint256 k, uint256 r) internal returns (address) { t = t * 10 + k; return address(uint160(r)); }
    function rv() internal view returns (address) { require(t == 1, "second key ran first"); return address(0); }
    function localIncWrite() external returns (uint256) { uint256 i = 1; mm[1][2] = 0; mm[2][2] = 0; mm[i][++i] = 9; return mm[1][2] * 10 + mm[2][2]; }
    function localIncRead() external returns (uint256) { uint256 i = 1; mm[1][2] = 7; mm[2][2] = 3; return mm[i][++i]; }
    function localIncCompound() external returns (uint256) { uint256 i = 1; mm[1][1] = 0; mm[2][1] = 0; mm[i][i++] += 5; return mm[1][1] * 10 + mm[2][1]; }
    function fixedValue() external returns (uint256) { uint256 i = 1; mf[1][2] = 0; mf[2][2] = 0; mf[i][++i] = 4; return mf[1][2] * 10 + mf[2][2]; }
    function structInner() external returns (uint256) { uint256 i = 1; ms[1].inner[2] = 0; ms[2].inner[2] = 0; ms[i].inner[++i] = 6; return ms[1].inner[2] * 10 + ms[2].inner[2]; }
    function bytesElemRead() external returns (uint256) { mb[1] = hex"0102"; t = 0; uint256 r = uint8(mb[f(1, 1)][f(2, 1)]); return t * 10 + r; }
    function callOrder() external returns (uint256) { t = 0; mm[f(1, 1)][f(2, 2)] = f(3, 9); return t; }
    function falseRevert() external returns (uint256) { t = 0; return allowance[fa(1, 1)][rv()]; }
    function dyn2() external returns (uint256) { uint256 i = 0; delete a2; a2.push(); a2.push(); a2[0].push(); a2[0].push(); a2[1].push(); a2[1].push(); a2[i][++i] = 5; return a2[0][1] * 10 + a2[1][1]; }
    function dyn2Read() external returns (uint256) { uint256 i = 0; delete a2; a2.push(); a2.push(); a2[0].push(7); a2[0].push(8); a2[1].push(3); a2[1].push(4); return a2[i][++i]; }
    function fixed2() external returns (uint256) { uint256 i = 0; f2[0][1] = 0; f2[1][1] = 0; f2[i][++i] = 5; return f2[0][1] * 10 + f2[1][1]; }
}

// An out-of-range enum constructor argument reverts the deployment.
contract EnumCtor {
    enum E { A, B, C }
    E public e;
    constructor(E v) { e = v; }
    function isC() external view returns (bool) { return e == E.C; }
}
