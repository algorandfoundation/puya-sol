// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

type U8 is uint8;
using {wordAdd as +, wordNeg as -} for U8 global;
function wordAdd(U8 a, U8) pure returns (U8 r) { assembly { r := a } }
function wordNeg(U8 a) pure returns (U8 r) { assembly { r := a } }

/// A narrow value that inline assembly wrote keeps its whole Yul word wherever solc moves it without cleaning it:
/// copies, same-type conversions, conditionals, internal call arguments and results (direct, virtual, `super`,
/// library, bound, through a pointer, a user-defined operator), modifier arguments, base constructor arguments and
/// returned tuples. Each external function reads the word back in assembly; `cleanUse` is a Solidity use, which
/// cleans, and so is a conversion from another type (the `otherType*` functions), whose clean value is what a
/// parameter, local or result that holds the word then holds.
library WordLib {
    function raw(uint8 v) internal pure returns (uint256 r) { assembly { r := v } }
    function id(uint8 v) internal pure returns (uint8) { return v; }
}

contract WordBase {
    uint256 public seen;
    constructor(uint8 v) { uint256 r; assembly { r := v } seen = r; }
    function virt(uint8 v) internal pure virtual returns (uint256 r) { r = v; }
    function sup(uint8 v) internal pure virtual returns (uint256 r) { assembly { r := v } }
}

contract YulWordBoundaries is WordBase {
    using WordLib for uint8;

    constructor() WordBase(dirty()) {}

    function raw8(uint8 v) internal pure returns (uint256 r) { assembly { r := v } }
    function rawBool(bool v) internal pure returns (uint256 r) { assembly { r := v } }
    function rawI8(int8 v) internal pure returns (uint256 r) { assembly { r := v } }
    function rawU128(uint128 v) internal pure returns (uint256 r) { assembly { r := v } }
    function rawB1(bytes1 v) internal pure returns (uint256 r) { assembly { r := v } }
    function rawAddr(address v) internal pure returns (uint256 r) { assembly { r := v } }
    function dirty() internal pure returns (uint8 x) { assembly { x := 0x1ff } }
    function passThrough(uint8 v) internal pure returns (uint8) { return v; }
    function dirtyLocalReturned() internal pure returns (uint8) { uint8 x; assembly { x := 0x1ff } return x; }
    function dirtyNamedAssigned() internal pure returns (uint8 r) { uint8 x; assembly { x := 0x1ff } r = x; }
    function pair() internal pure returns (uint8 a, uint8 b) { assembly { a := 0x1ff b := 1 } }
    function pairLocals() internal pure returns (uint8, uint8) { uint8 x; assembly { x := 0x1ff } return (x, 1); }
    function pairChosen(bool c) internal pure returns (uint8, uint8) {
        uint8 x;
        assembly { x := 0x1ff }
        return c ? (x, 2) : (3, 4);
    }
    function virt(uint8 v) internal pure override returns (uint256 r) { assembly { r := v } }
    function sup(uint8 v) internal pure override returns (uint256 r) { return super.sup(v); }
    modifier m(uint8 v) { uint256 r; assembly { r := v } require(r == 0x1ff, "clean"); _; }
    function guarded(uint8 v) internal pure m(v) returns (uint256) { return v; }
    enum E { A, B }
    function rawE(E v) internal pure returns (uint256 r) { assembly { r := v } }
    function rawU(U8 v) internal pure returns (uint256 r) { assembly { r := v } }
    function rawU32(uint32 v) internal pure returns (uint256 r) { assembly { r := v } }
    function pick(bool c, uint16 d) internal pure returns (uint16) {
        if (c) return d;
        return uint16(bytes2(0xabcd));
    }

    function localCopy() external pure returns (uint256 r) {
        uint8 x;
        assembly { x := 0x1ff }
        uint8 y = x;
        assembly { r := y }
    }
    function conditional(bool c) external pure returns (uint256 r) {
        uint8 x;
        uint8 z = 3;
        assembly { x := 0x1ff }
        uint8 y = c ? x : z;
        assembly { r := y }
    }
    function sameTypeConversion() external pure returns (uint256 r) {
        uint8 x;
        assembly { x := 0x1ff }
        uint8 y = uint8(x);
        assembly { r := y }
    }
    function parenthesized() external pure returns (uint256 r) {
        uint8 x;
        assembly { x := 0x1ff }
        uint8 y = (x);
        assembly { r := y }
    }
    function tupleAssign() external pure returns (uint256 r) {
        uint8 x;
        uint8 a;
        uint8 b;
        assembly { x := 0x1ff }
        (a, b) = (x, 1);
        assembly { r := a }
    }
    function tupleConditionalDeclared(bool c) external pure returns (uint256 r) {
        uint8 x;
        uint8 b = 2;
        uint8 d = 3;
        assembly { x := 0x1ff }
        (uint8 p, ) = c ? (x, b) : (d, b);
        assembly { r := p }
    }
    function tupleConditionalAssigned(bool c) external pure returns (uint256 r) {
        uint8 x;
        uint8 b = 2;
        uint8 d = 3;
        uint8 p;
        uint8 q;
        assembly { x := 0x1ff }
        (p, q) = c ? (x, b) : (d, b);
        assembly { r := p }
    }
    function tupleConditionalReturned(bool c) external pure returns (uint256 r) {
        (uint8 p, ) = pairChosen(c);
        assembly { r := p }
    }
    function tupleConditionalMixed(bool c) external pure returns (uint256 r) {
        uint8 x;
        uint8 b = 2;
        uint8 d = 3;
        assembly { x := 0x1ff }
        (uint8 p, ) = c ? (x, 2) : (d, b);
        assembly { r := p }
    }
    function tupleConditionalNested(bool c, bool e) external pure returns (uint256 r) {
        uint8 x;
        uint8 b = 2;
        uint8 d = 3;
        assembly { x := 0x1ff }
        (uint8 p, ) = c ? (e ? (x, b) : (d, b)) : (d, b);
        assembly { r := p }
    }
    function tupleConditionalSwapped(bool c) external pure returns (uint256 r) {
        uint8 x;
        uint8 b = 2;
        uint8 p;
        uint8 q;
        assembly { x := 0x1ff }
        (p, q) = c ? (x, b) : (b, x);
        uint8 z = c ? p : q;
        assembly { r := z }
    }
    function callArgument() external pure returns (uint256) {
        uint8 x;
        assembly { x := 0x1ff }
        return raw8(x);
    }
    function callResult() external pure returns (uint256 r) {
        uint8 y = dirty();
        assembly { r := y }
    }
    function identity() external pure returns (uint256 r) {
        uint8 x;
        assembly { x := 0x1ff }
        uint8 y = passThrough(x);
        assembly { r := y }
    }
    function returnStatement() external pure returns (uint256 r) {
        uint8 y = dirtyLocalReturned();
        assembly { r := y }
    }
    function namedAssigned() external pure returns (uint256 r) {
        uint8 y = dirtyNamedAssigned();
        assembly { r := y }
    }
    function resultAsArgument() external pure returns (uint256) { return raw8(dirty()); }
    function tupleReturn() external pure returns (uint256 r) {
        (uint8 y, ) = pair();
        assembly { r := y }
    }
    function tupleReturnLocals() external pure returns (uint256 r) {
        (uint8 y, ) = pairLocals();
        assembly { r := y }
    }
    function tupleAssignFromCall() external pure returns (uint256 r) {
        uint8 y;
        uint8 z;
        (y, z) = pair();
        assembly { r := y }
    }
    function boolArg() external pure returns (uint256) {
        bool b;
        assembly { b := 2 }
        return rawBool(b);
    }
    function signedArg() external pure returns (uint256) {
        int8 x;
        assembly { x := 0x17f }
        return rawI8(x);
    }
    function wideArg() external pure returns (uint256) {
        uint128 x;
        assembly { x := not(0) }
        return rawU128(x);
    }
    function bytesArg() external pure returns (uint256) {
        bytes1 x;
        assembly { x := 0x1ff }
        return rawB1(x);
    }
    function addressArg() external pure returns (uint256) {
        address a;
        assembly { a := not(0) }
        return rawAddr(a);
    }
    function namedArgument() external pure returns (uint256) {
        uint8 x;
        assembly { x := 0x1ff }
        return raw8({v: x});
    }
    function conditionalArgument(bool c) external pure returns (uint256) {
        uint8 x;
        assembly { x := 0x1ff }
        return raw8(c ? x : 3);
    }
    function assignmentArgument() external pure returns (uint256) {
        uint8 x;
        uint8 y;
        assembly { x := 0x1ff }
        return raw8(y = x);
    }
    function conversionArgument() external pure returns (uint256) {
        uint8 x;
        assembly { x := 0x1ff }
        return raw8(uint8(x));
    }
    function virtualCall() external pure returns (uint256) {
        uint8 x;
        assembly { x := 0x1ff }
        return virt(x);
    }
    function superCall() external pure returns (uint256) {
        uint8 x;
        assembly { x := 0x1ff }
        return sup(x);
    }
    function libraryCall() external pure returns (uint256) {
        uint8 x;
        assembly { x := 0x1ff }
        return WordLib.raw(x);
    }
    /// solc's legacy codegen cleans the value a bound function is called on; via-IR passes it as it is.
    function boundCall() external pure returns (uint256) {
        uint8 x;
        assembly { x := 0x1ff }
        return x.raw();
    }
    function libraryIdentity() external pure returns (uint256 r) {
        uint8 x;
        assembly { x := 0x1ff }
        uint8 y = WordLib.id(x);
        assembly { r := y }
    }
    function pointerArgument() external pure returns (uint256) {
        function(uint8) internal pure returns (uint256) g = raw8;
        g = virt;
        uint8 x;
        assembly { x := 0x1ff }
        return g(x);
    }
    function pointerResult() external pure returns (uint256 r) {
        function() internal pure returns (uint8) h = dirty;
        h = dirtyLocalReturned;
        uint8 y = h();
        assembly { r := y }
    }
    function modifierArgument() external pure returns (uint256) {
        uint8 x;
        assembly { x := 0x1ff }
        return guarded(x);
    }
    function cleanUse() external pure returns (uint256) {
        uint8 x;
        assembly { x := 0x1ff }
        return x;
    }

    function enumArgument() external pure returns (uint256) {
        E e;
        assembly { e := 0x101 }
        return rawE(e);
    }
    function valueTypeArgument() external pure returns (uint256) {
        U8 u;
        assembly { u := 0x1ff }
        return rawU(u);
    }
    function operatorArgument() external pure returns (uint256 r) {
        U8 u;
        assembly { u := 0x1ff }
        U8 z = u + U8.wrap(1);
        assembly { r := z }
    }
    function unaryOperatorArgument() external pure returns (uint256 r) {
        U8 u;
        assembly { u := 0x1ff }
        U8 z = -u;
        assembly { r := z }
    }
    function operatorCleanUse() external pure returns (uint256) {
        U8 u;
        assembly { u := 0x1ff }
        return U8.unwrap(u + U8.wrap(1));
    }
    function operatorFunctionCalled() external pure returns (uint256 r) {
        U8 u;
        assembly { u := 0x1ff }
        U8 z = wordAdd(u, U8.wrap(1));
        assembly { r := z }
    }
    function wordParameter() external pure returns (uint256) {
        uint32 x;
        assembly { x := 0x1ffffffff }
        return rawU32(x);
    }
    function otherTypeArgument() external pure returns (uint256) {
        bytes4 b = 0x12345678;
        return rawU32(uint32(b));
    }
    function otherTypeWidened() external pure returns (uint256) {
        uint16 d;
        assembly { d := 0x1ffff }
        return rawU32(d);
    }
    function otherTypeLocal() external pure returns (uint256 r) {
        uint32 y = uint32(bytes4(0x12345678));
        assembly { r := y }
    }
    function wordResult() external pure returns (uint256 r) {
        uint16 d;
        assembly { d := 0x1ffff }
        uint16 y = pick(true, d);
        assembly { r := y }
    }
    function otherTypeReturned() external pure returns (uint256 r) {
        uint16 d;
        assembly { d := 0x1ffff }
        uint16 y = pick(false, d);
        assembly { r := y }
    }

    // An internal function pointer that assembly gave a word past uint64.
    function seven() internal pure returns (uint256) { return 7; }
    function rawPointer(function() internal pure returns (uint256) g) internal pure returns (uint256 r) { assembly { r := g } }
    function pointerWord() external pure returns (uint256 r) {
        function() internal pure returns (uint256) f;
        assembly { f := 0x10000000000000005 }
        assembly { r := f }
    }
    function pointerCopy() external pure returns (uint256 r) {
        function() internal pure returns (uint256) f;
        assembly { f := 0x10000000000000005 }
        function() internal pure returns (uint256) g = f;
        assembly { r := g }
    }
    function pointerPassed() external pure returns (uint256) {
        function() internal pure returns (uint256) f;
        assembly { f := 0x10000000000000005 }
        return rawPointer(f);
    }
    function pointerCall() external pure returns (uint256) {
        function() internal pure returns (uint256) f;
        assembly { f := 0x10000000000000005 }
        return f();
    }
    function pointerRoundTrip() external pure returns (uint256) {
        function() internal pure returns (uint256) f = seven;
        uint256 w;
        assembly { w := f }
        function() internal pure returns (uint256) g;
        assembly { g := w }
        return g();
    }
}
