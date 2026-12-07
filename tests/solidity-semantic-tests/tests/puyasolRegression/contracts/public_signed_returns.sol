// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// A public or external function returns a signed integer of 64 bits or less
// as a 256-bit two's complement at its ABI boundary, while its body and its
// Solidity callers hold the solc carrier. Every internal callable of such a
// function (a freestanding public library function, a host-bound one, a
// contract method's private carrier, a super copy) and every internal call to
// it must agree on one carrier, at the type's bounds, in every consumer:
// comparison, arithmetic, widening, destructuring, aggregate members.

type Tick is int24;

struct Signed8 { int8 a; uint8 b; }

interface IPing { function ping() external view returns (uint256); }

library SignedLib {
    modifier passes() { _; }

    // Freestanding: no modifier, function-pointer parameter or self-call.
    function same(int56 a) public pure returns (int56) { return a; }
    function widen(int24 a) external pure returns (int56) { return a; }
    function named(int56 a) external pure returns (int56 r) { r = a; }
    function early(int56 a, bool flip) external pure returns (int56) {
        if (flip) return ~a;
        return a;
    }
    function asmNamed(int56 a) external pure returns (int56 r) { assembly { r := a } }
    // Only the low 56 bits: the ABI boundary sign-extends them (solc cleanup).
    function asmDirty(int56 a) external pure returns (int56 r) { assembly { r := and(a, 0xffffffffffffff) } }
    function unnamedDefault() external pure returns (int56) {}
    function tuple(int56 a, int8 b) external pure returns (int56, uint8, int8) { return (a, uint8(b), b); }
    function pair(int56 a) external pure returns (int56[2] memory r) { r[0] = a; r[1] = ~a; }
    function record(int8 a) external pure returns (Signed8 memory) { return Signed8(a, uint8(a)); }
    function tick(int24 a) external pure returns (Tick) { return Tick.wrap(a); }
    function i8(int8 a) external pure returns (int8) { return a; }
    function i64(int64 a) external pure returns (int64) { return a; }
    function i72(int72 a) external pure returns (int72) { return a; }
    function i256(int256 a) external pure returns (int256) { return a; }
    function params(int8 a, int56 b, Tick c) external pure returns (int256) {
        return int256(a) + b + Tick.unwrap(c);
    }

    // Host-bound: built inside the calling contract.
    function viaModifier(int56 a) external pure passes returns (int56) { return a; }
    function viaPointer(int56 a, function() external view returns (uint256)) external pure returns (int56) {
        return a;
    }
    function viaSelf(int56 a, bool call) external view returns (int56) {
        if (call) IPing(address(this)).ping();
        return a;
    }
    function viaClosure(int56 a, bool call) external view returns (int56) { return selfBound(a, call); }
    function selfBound(int56 a, bool call) internal view returns (int56) {
        if (call) IPing(address(this)).ping();
        return a;
    }
    function dirtyViaPointer(int56 a, function() external view returns (uint256)) external pure returns (int56 r) {
        assembly { r := and(a, 0xffffffffffffff) }
    }
    function tupleViaPointer(int56 a, int8 b, function() external view returns (uint256))
        external pure returns (int56 x, int8 y)
    {
        x = a;
        y = b;
    }
    function tupleViaModifier(int56 a, int8 b) external pure passes returns (int56, int8) { return (a, b); }
    function paramsViaPointer(int8 a, int56 b, function() external view returns (uint256))
        external pure returns (int256)
    {
        return int256(a) + b;
    }
}

contract PublicSignedLibraryCalls is IPing {
    using SignedLib for int56;

    function ping() external pure returns (uint256) { return 7; }

    function freestanding(int56 a) external pure
        returns (int56 value, bool equal, bool negative, int56 wrapped, int256 widened)
    {
        value = SignedLib.same(a);
        equal = SignedLib.same(a) == a;
        negative = SignedLib.same(a) < 0;
        unchecked { wrapped = SignedLib.same(a) - 1; }
        widened = SignedLib.same(a);
    }

    function boundCall(int56 a) external pure
        returns (int56 value, bool equal, bool negative, int56 wrapped, int256 widened)
    {
        value = a.same();
        equal = a.same() == a;
        negative = a.same() < 0;
        unchecked { wrapped = a.same() - 1; }
        widened = a.same();
    }

    function forms(int56 a, int24 c, bool flip) external pure
        returns (int56 named, int56 early, int56 asmNamed, int56 asmDirty, int56 widened, bool equal)
    {
        named = SignedLib.named(a);
        early = SignedLib.early(a, flip);
        asmNamed = SignedLib.asmNamed(a);
        asmDirty = SignedLib.asmDirty(a);
        widened = SignedLib.widen(c);
        equal = SignedLib.named(a) == a && SignedLib.asmNamed(a) == a && SignedLib.asmDirty(a) == a
            && SignedLib.widen(c) == c && SignedLib.unnamedDefault() == 0
            && SignedLib.early(a, flip) == (flip ? ~a : a);
    }

    function edges(int8 a, int64 b, int72 c, int256 d) external pure
        returns (int8, int64, int72, int256, bool)
    {
        bool equal = SignedLib.i8(a) == a && SignedLib.i64(b) == b && SignedLib.i72(c) == c
            && SignedLib.i256(d) == d && (SignedLib.i8(a) < 0) == (a < 0) && (SignedLib.i64(b) < 0) == (b < 0);
        return (SignedLib.i8(a), SignedLib.i64(b), SignedLib.i72(c), SignedLib.i256(d), equal);
    }

    function udvt(int24 a) external pure returns (int24 value, bool equal) {
        value = Tick.unwrap(SignedLib.tick(a));
        equal = Tick.unwrap(SignedLib.tick(a)) == a;
    }

    function viaModifier(int56 a) external pure
        returns (int56 value, bool equal, bool negative, int56 wrapped, int256 widened)
    {
        value = SignedLib.viaModifier(a);
        equal = SignedLib.viaModifier(a) == a;
        negative = SignedLib.viaModifier(a) < 0;
        unchecked { wrapped = SignedLib.viaModifier(a) - 1; }
        widened = SignedLib.viaModifier(a);
    }

    function viaPointer(int56 a) external view
        returns (int56 value, bool equal, bool negative, int56 wrapped, int256 widened)
    {
        value = SignedLib.viaPointer(a, this.ping);
        equal = SignedLib.viaPointer(a, this.ping) == a;
        negative = SignedLib.viaPointer(a, this.ping) < 0;
        unchecked { wrapped = SignedLib.viaPointer(a, this.ping) - 1; }
        widened = SignedLib.viaPointer(a, this.ping);
    }

    function viaSelf(int56 a) external view
        returns (int56 value, bool equal, bool negative, int56 wrapped, int256 widened)
    {
        value = SignedLib.viaSelf(a, false);
        equal = SignedLib.viaSelf(a, false) == a;
        negative = SignedLib.viaSelf(a, false) < 0;
        unchecked { wrapped = SignedLib.viaSelf(a, false) - 1; }
        widened = SignedLib.viaSelf(a, false);
    }

    function viaClosure(int56 a) external view
        returns (int56 value, bool equal, bool negative, int56 wrapped, int256 widened)
    {
        value = a.viaClosure(false);
        equal = a.viaClosure(false) == a;
        negative = a.viaClosure(false) < 0;
        unchecked { wrapped = a.viaClosure(false) - 1; }
        widened = a.viaClosure(false);
    }

    function dirtyViaPointer(int56 a) external view returns (int56 value, bool equal) {
        value = SignedLib.dirtyViaPointer(a, this.ping);
        equal = SignedLib.dirtyViaPointer(a, this.ping) == a;
    }

    function tuples(int56 a, int8 b) external view returns (int56 x, uint8 y, int8 z, bool equal) {
        (x, y, z) = SignedLib.tuple(a, b);
        (int56 p, int8 q) = SignedLib.tupleViaPointer(a, b, this.ping);
        (int56 r, int8 s) = SignedLib.tupleViaModifier(a, b);
        equal = x == a && z == b && p == a && q == b && r == a && s == b;
    }

    function aggregates(int56 a, int8 b) external pure
        returns (int56 first, int56 second, int8 member, uint8 other, bool equal)
    {
        int56[2] memory values = SignedLib.pair(a);
        Signed8 memory rec = SignedLib.record(b);
        (first, second, member, other) = (values[0], values[1], rec.a, rec.b);
        equal = SignedLib.pair(a)[0] == a && SignedLib.pair(a)[1] == ~a && SignedLib.record(b).a == b;
    }

    function params(int8 a, int56 b, int24 c) external view
        returns (int256 passed, int256 literals, int256 hosted)
    {
        passed = SignedLib.params(a, b, Tick.wrap(c));
        literals = SignedLib.params(type(int8).min, type(int56).min, Tick.wrap(type(int24).min));
        hosted = SignedLib.paramsViaPointer(a, b, this.ping);
    }
}

contract PublicSignedBase {
    function base(int56 a) public pure virtual returns (int56) { return a; }
}

contract PublicSignedMethodCalls is PublicSignedBase {
    modifier passes() { _; }

    function method(int56 a) public pure returns (int56) { return a; }
    function modified(int56 a) public pure passes returns (int56) { return a; }
    function base(int56 a) public pure override returns (int56) { return ~a; }
    function pair(int56 a, int8 b) public pure returns (int56, int8) { return (a, b); }

    function viaMethod(int56 a) external pure
        returns (int56 value, bool equal, bool negative, int56 wrapped, int256 widened)
    {
        value = method(a);
        equal = method(a) == a;
        negative = method(a) < 0;
        unchecked { wrapped = method(a) - 1; }
        widened = method(a);
    }

    function viaModified(int56 a) external pure
        returns (int56 value, bool equal, bool negative, int56 wrapped, int256 widened)
    {
        value = modified(a);
        equal = modified(a) == a;
        negative = modified(a) < 0;
        unchecked { wrapped = modified(a) - 1; }
        widened = modified(a);
    }

    function viaSuper(int56 a) external pure
        returns (int56 value, bool equal, bool negative, int56 wrapped, int256 widened)
    {
        value = super.base(a);
        equal = super.base(a) == a && base(a) == ~a;
        negative = super.base(a) < 0;
        unchecked { wrapped = super.base(a) - 1; }
        widened = super.base(a);
    }

    function viaPair(int56 a, int8 b) external pure returns (int56 x, int8 y, bool equal) {
        (x, y) = pair(a, b);
        (int56 p, ) = pair(a, b);
        equal = p == a && x == a && y == b;
    }
}
