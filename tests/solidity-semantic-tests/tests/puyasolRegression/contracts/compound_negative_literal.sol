// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

/// `x op= <negative literal>` on signed integers of 64 bits or less: the literal takes the target's type.
contract CompoundNegativeLiteral {
    int8 public stored = 100;

    function add8(int8 x) external pure returns (int8) { x += -3; return x; }
    function sub8(int8 x) external pure returns (int8) { x -= -3; return x; }
    function mul8(int8 x) external pure returns (int8) { x *= -3; return x; }
    function div8(int8 x) external pure returns (int8) { x /= -3; return x; }
    function mod8(int8 x) external pure returns (int8) { x %= -3; return x; }
    function and8(int8 x) external pure returns (int8) { x &= -3; return x; }
    function or8(int8 x) external pure returns (int8) { x |= -3; return x; }
    function xor8(int8 x) external pure returns (int8) { x ^= -3; return x; }

    function add16(int16 x) external pure returns (int16) { x += -3; return x; }
    function sub16(int16 x) external pure returns (int16) { x -= -3; return x; }
    function mul16(int16 x) external pure returns (int16) { x *= -3; return x; }
    function div16(int16 x) external pure returns (int16) { x /= -3; return x; }
    function mod16(int16 x) external pure returns (int16) { x %= -3; return x; }
    function and16(int16 x) external pure returns (int16) { x &= -3; return x; }
    function or16(int16 x) external pure returns (int16) { x |= -3; return x; }
    function xor16(int16 x) external pure returns (int16) { x ^= -3; return x; }

    function add32(int32 x) external pure returns (int32) { x += -3; return x; }
    function sub32(int32 x) external pure returns (int32) { x -= -3; return x; }
    function mul32(int32 x) external pure returns (int32) { x *= -3; return x; }
    function div32(int32 x) external pure returns (int32) { x /= -3; return x; }
    function mod32(int32 x) external pure returns (int32) { x %= -3; return x; }
    function and32(int32 x) external pure returns (int32) { x &= -3; return x; }
    function or32(int32 x) external pure returns (int32) { x |= -3; return x; }
    function xor32(int32 x) external pure returns (int32) { x ^= -3; return x; }

    function add64(int64 x) external pure returns (int64) { x += -3; return x; }
    function sub64(int64 x) external pure returns (int64) { x -= -3; return x; }
    function mul64(int64 x) external pure returns (int64) { x *= -3; return x; }
    function div64(int64 x) external pure returns (int64) { x /= -3; return x; }
    function mod64(int64 x) external pure returns (int64) { x %= -3; return x; }
    function and64(int64 x) external pure returns (int64) { x &= -3; return x; }
    function or64(int64 x) external pure returns (int64) { x |= -3; return x; }
    function xor64(int64 x) external pure returns (int64) { x ^= -3; return x; }

    function divMinusOne8(int8 x) external pure returns (int8) { x /= -1; return x; }
    function mulMinusOne64(int64 x) external pure returns (int64) { x *= -1; return x; }
    function addUnchecked8(int8 x) external pure returns (int8) { unchecked { x += -3; } return x; }
    function mulUnchecked32(int32 x) external pure returns (int32) { unchecked { x *= -3; } return x; }
    function addStored() external returns (int8) { stored += -3; return stored; }
}
