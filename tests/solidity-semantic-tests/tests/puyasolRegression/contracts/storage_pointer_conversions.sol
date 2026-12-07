// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// A storage pointer's slot handle converted to a memory value at the sites
// the copy, ternary and modifier fixes do not cover: struct constructor arguments, inline array
// elements, a memory component of a conditional tuple whose branch is storage,
// a tuple conditional returned to memory returns, and a memory modifier
// parameter given a storage argument. Each is a copy (solc's storage -> memory
// conversion). Every function re-initialises the state it reads.

struct Inner { uint128 a; uint64 b; uint256 c; }
struct Outer { uint256 x; Inner p; Inner q; }
struct Wrap { uint256 k; Inner inner; }
struct SW { string s; uint256 n; }
struct Dyn { uint256 n; string s; uint256[] xs; }
struct DW { Dyn d; uint256 k; }

contract StoragePointerConversions {
    Outer s;
    bytes b1;
    bytes b2;
    string s1;
    string s2;
    Dyn d1;

    function reset() internal {
        s.p = Inner(1, 2, 3);
        s.q = Inner(4, 5, 6);
        b1 = hex"0102";
        b2 = hex"03";
        s1 = "abc";
        s2 = "xy";
        d1.n = 1; d1.s = "d1"; delete d1.xs; d1.xs.push(11);
    }

    function getP() internal view returns (Inner storage) { return s.p; }
    function getPN() internal view returns (Inner storage, uint256) { return (s.p, 1); }

    // ---- struct constructors
    function constructNamed() external returns (uint256, uint256, uint256, uint256, uint256) {
        reset();
        Inner storage p = s.p;
        Wrap memory w = Wrap({k: 1, inner: p});
        w.inner.a = 100;  // the copy, not storage
        p.c = 33;         // storage, not the copy
        return (w.k, w.inner.a, w.inner.c, s.p.a, s.p.c);
    }

    function constructPositional() external returns (uint256, uint256, uint256, uint256, uint256) {
        reset();
        Inner storage p = s.p;
        Wrap memory w = Wrap(2, p);
        Wrap memory v = Wrap(3, getP());
        w.inner.b = 99;  // v holds its own copy
        return (w.k, w.inner.b, v.inner.b, s.p.b, v.k);
    }

    function constructTernary(bool c) external returns (uint256, uint256, uint256, uint256) {
        reset();
        Inner storage p = s.p;
        Inner storage q = s.q;
        Wrap memory w = Wrap(1, c ? p : q);
        w.inner.a = 100;
        return (w.inner.a, w.inner.c, s.p.a, s.q.a);
    }

    function constructString() external returns (uint256, uint256, uint256) {
        reset();
        string storage ss = s1;
        SW memory w = SW(ss, 1);
        s1 = "abcdef";
        return (bytes(w.s).length, w.n, bytes(s1).length);
    }

    function constructDynamic() external returns (uint256, uint256, uint256, uint256, uint256) {
        reset();
        Dyn storage pd = d1;
        DW memory w = DW(pd, 1);
        w.d.xs[0] = 99;
        return (w.d.xs.length, w.d.xs[0], d1.xs[0], w.d.n, w.k);
    }

    // ---- inline arrays
    function inlineArray() external returns (uint256, uint256, uint256, uint256, uint256) {
        reset();
        Inner storage p = s.p;
        Inner storage q = s.q;
        Inner[2] memory a2 = [p, q];
        a2[0].a = 100;
        p.c = 33;
        return (a2[0].a, a2[0].c, a2[1].a, s.p.a, s.p.c);
    }

    function inlineArrayCall() external returns (uint256, uint256, uint256) {
        reset();
        Inner storage p = s.p;
        Inner storage q = s.q;
        Inner[2] memory a2 = [getP(), s.q];
        return (a2[0].a, a2[1].a, [p, q][1].c);
    }

    function inlineArrayBytes() external returns (uint256, uint256, uint256, uint256) {
        reset();
        string storage ss = s1;
        string[2] memory a2 = [ss, s2];
        bytes storage sb = b1;
        bytes[2] memory b = [sb, b2];
        s1 = "abcdef";
        return (bytes(a2[0]).length, bytes(a2[1]).length, b[0].length, b[1].length);
    }

    // ---- conditional tuples whose common component type is memory
    function tupleStorageOrMemory(bool c) external returns (uint256, uint256, uint256, uint256, uint256) {
        reset();
        Inner memory n = Inner(20, 21, 22);
        Inner storage p = s.p;
        (Inner memory m, uint256 x) = c ? (p, 1) : (n, 2);
        m.b = 77;
        p.c = 55;
        return (x, m.a, m.c, s.p.b, s.p.c);
    }

    function tupleAssignStorageOrMemory(bool c) external returns (uint256, uint256, uint256, uint256, uint256) {
        reset();
        Inner memory n = Inner(20, 21, 22);
        Inner storage p = s.p;
        Inner memory m;
        uint256 x;
        (m, x) = c ? (p, 1) : (n, 2);
        m.b = 77;
        p.c = 55;
        return (x, m.a, m.c, s.p.b, s.p.c);
    }

    function tupleCallOrMemory(bool c) external returns (uint256, uint256, uint256, uint256) {
        reset();
        Inner memory n = Inner(20, 21, 22);
        (Inner memory m, uint256 x) = c ? getPN() : (n, uint256(2));
        m.b = 77;
        return (x, m.a, m.c, s.p.b);
    }

    function tupleStringMemory(bool c) external returns (uint256, uint256) {
        reset();
        string memory t = "t";
        (string memory ms, uint256 n) = c ? (s1, 1) : (t, 2);
        s1 = "abcdef";
        return (bytes(ms).length, n);
    }

    // ---- a tuple conditional returned to memory returns
    function selectPair(bool c) internal view returns (Inner memory, uint256) {
        Inner storage p = s.p;
        Inner storage q = s.q;
        return c ? (p, 1) : (q, 2);
    }

    function returnTupleTernary(bool c) external returns (uint256, uint256, uint256, uint256, uint256) {
        reset();
        (Inner memory m, uint256 n) = selectPair(c);
        m.a = 100;
        return (n, m.a, m.c, s.p.a, s.q.a);
    }

    function returnTupleCall() internal view returns (Inner memory, uint256) { return getPN(); }

    function returnTupleFromCall() external returns (uint256, uint256, uint256, uint256) {
        reset();
        (Inner memory m, uint256 n) = returnTupleCall();
        m.a = 100;
        return (n, m.a, m.c, s.p.a);
    }

    // ---- memory modifier parameters given a storage argument
    modifier snapshot(Inner memory x) {
        uint256 before = x.a;
        _;
        require(before == 1 && x.a == 1, "modifier parameter is not a copy");
    }

    modifier guard(Inner memory x) {
        require(x.a < 100);
        _;
    }

    function writeThrough(Inner storage y) internal snapshot(y) returns (uint256) {
        y.a = 7;
        return y.a;
    }

    // `guard` is used twice, so it lowers to a shared guard subroutine (buildGuardCall).
    function guarded(Inner storage y) internal view guard(y) returns (uint256) {
        return y.c;
    }

    function guardedAgain(Inner storage y) internal view guard(y) returns (uint256) {
        return y.b;
    }

    function modifierMemoryArgument() external returns (uint256, uint256, uint256, uint256) {
        reset();
        uint256 r = writeThrough(s.p);
        return (r, s.p.a, guarded(s.q), guardedAgain(s.p));
    }
}

/// Builtin hash and abi.decode arguments: a `bytes storage` local or call result passes the stored bytes.
abstract contract Hashes {
    bytes b1;

    function bytesRef() internal view returns (bytes storage) { return b1; }

    function hashes() external returns (uint256, uint256, uint256) {
        b1 = hex"0102";
        bytes storage sb = b1;
        return (keccak256(sb) == keccak256(hex"0102") ? 1 : 0,
            sha256(sb) == sha256(hex"0102") ? 1 : 0,
            keccak256(bytesRef()) == keccak256(hex"0102") ? 1 : 0);
    }

    function decoded() external returns (uint256) {
        b1 = abi.encode(uint256(77));
        bytes storage sb = b1;
        return abi.decode(sb, (uint256));
    }
}

contract StoragePointerHashes is Hashes {}

/// The assembly computes a raw slot, so this program's storage handles are plain biguint slots
/// (no anchor boxes). There the unfixed compiler accepted `keccak256(sb)` / `sha256(sb)` and hashed
/// the slot number, folded to a constant, and decoded the slot number in `abi.decode(sb, ...)`
/// (always out of bounds), without any error.
contract StoragePointerHashesRawSlots is Hashes {
    function rawSlot() external view returns (uint256 v) {
        assembly { v := sload(keccak256(0, 0x20)) }
    }
}
