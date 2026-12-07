// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

/// Signed `/`, `%` and `>>` of at most 64 bits whose right operand is a constant.
contract SignedConstantOperands {
    int64 constant K = -7;

    function div3(int64 a) external pure returns (int64) { return a / 3; }
    function divNeg3(int64 a) external pure returns (int64) { return a / -3; }
    function div1(int64 a) external pure returns (int64) { return a / 1; }
    function divNeg1(int64 a) external pure returns (int64) { return a / -1; }
    function divK(int64 a) external pure returns (int64) { return a / K; }
    function divSum(int64 a) external pure returns (int64) { return a / (2 + 1); }
    function mod3(int64 a) external pure returns (int64) { return a % 3; }
    function modNeg3(int64 a) external pure returns (int64) { return a % -3; }
    function modNeg1(int64 a) external pure returns (int64) { return a % -1; }
    function modK(int64 a) external pure returns (int64) { return a % K; }
    function sar0(int64 a) external pure returns (int64) { return a >> 0; }
    function sar3(int64 a) external pure returns (int64) { return a >> 3; }
    function sar63(int64 a) external pure returns (int64) { return a >> 63; }
    function sar64(int64 a) external pure returns (int64) { return a >> 64; }
    function sar200(int64 a) external pure returns (int64) { return a >> 200; }
    function sar300(int64 a) external pure returns (int64) { return a >> 300; }

    function uncheckedDivNeg1(int64 a) external pure returns (int64) { unchecked { return a / -1; } }
    function uncheckedDiv3(int64 a) external pure returns (int64) { unchecked { return a / 3; } }
    function uncheckedModNeg3(int64 a) external pure returns (int64) { unchecked { return a % -3; } }

    function div8(int8 a) external pure returns (int8) { return a / 3; }
    function div8Neg1(int8 a) external pure returns (int8) { return a / -1; }
    function unchecked8Neg1(int8 a) external pure returns (int8) { unchecked { return a / -1; } }
    function mod16(int16 a) external pure returns (int16) { return a % -5; }
    function sar32(int32 a) external pure returns (int32) { return a >> 5; }
    function div40(int40 a) external pure returns (int40) { return a / 1000; }
    function div56Neg1(int56 a) external pure returns (int56) { return a / -1; }

    function divAssign(int64 a) external pure returns (int64) { a /= 3; return a; }
    function modAssign(int64 a) external pure returns (int64) { a %= -3; return a; }
    function sarAssign(int64 a) external pure returns (int64) { a >>= 2; return a; }

    // The left operand is evaluated once, before the operation.
    int64 public counter;
    int64[] values;

    function bump() internal returns (int64) { counter += 10; return counter; }
    function callDiv() external returns (int64 r, int64 c) { r = bump() / 3; c = counter; }
    function callMod() external returns (int64 r, int64 c) { r = -bump() % 7; c = counter; }
    function callSar() external returns (int64 r, int64 c) { r = -bump() >> 2; c = counter; }
    function incDiv(int64 a) external pure returns (int64 r, int64 next) { r = (a++) / 3; next = a; }
    function preIncMod(int64 a) external pure returns (int64 r, int64 next) { r = (--a) % -3; next = a; }
    function chained(int64 a) external pure returns (int64) { return ((a / 3) / -2 % 5) >> 1; }
    function selected(int64 a, bool negate) external pure returns (int64) { return (negate ? -a : a) / 3; }
    function widened(int8 a) external pure returns (int64) { return int64(a) / 3 + (int64(a) >> 1); }
    function narrowed(int64 a) external pure returns (int16) { return int16(a) % 7; }
    function looped(int64 n) external pure returns (int64 s) {
        for (int64 i = -n; i <= n; ++i) s += i / 3 - i % 3 + (i >> 1);
    }
    function stored(int64 a) external returns (int64) {
        values.push(a);
        values.push(a / 3);
        return values[0] % 5 + (values[1] >> 1) + values[values.length - 1] / -2;
    }
    function uncheckedChain(int64 a) external pure returns (int64) { unchecked { return (a / -1) / 3 % 4; } }

    // A variable right operand: the shared helper.
    function constLeft(int64 b) external pure returns (int64) { return 100 / b; }
    function divVar(int64 a, int64 b) external pure returns (int64) { return a / b; }
    function modVar(int64 a, int64 b) external pure returns (int64) { return a % b; }
    function sarVar(int64 a, uint8 n) external pure returns (int64) { return a >> n; }
}
