// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

/// A compound assignment whose right side is a negative number literal: the literal stayed in its 256-bit two's
/// complement form, so `int32 r; r *= -1` multiplied a uint64 by a biguint (puya: "incompatible argument types on
/// Intrinsic(mulw)"; Witnet's WitnetRequestBoard decodeHalfFloat in the full-compilation bench).
contract CompoundNegativeLiterals {
    function mul32(int32 r) external pure returns (int32) {
        r *= -1;
        return r;
    }

    function mul32Unchecked(int32 r) external pure returns (int32) {
        unchecked {
            r *= -1;
        }
        return r;
    }

    function add16(int16 r) external pure returns (int16) {
        r += -300;
        return r;
    }

    function sub8(int8 r) external pure returns (int8) {
        r -= -5;
        return r;
    }

    function div32(int32 r) external pure returns (int32) {
        r /= -2;
        return r;
    }

    function mod32(int32 r) external pure returns (int32) {
        r %= -3;
        return r;
    }

    function mul64(int64 r) external pure returns (int64) {
        r *= -1;
        return r;
    }

    function mul128(int128 r) external pure returns (int128) {
        r *= -3;
        return r;
    }
}
