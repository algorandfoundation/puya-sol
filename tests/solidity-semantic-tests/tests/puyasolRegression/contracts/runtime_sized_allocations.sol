// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// Memory objects whose size is not known at compile time: an allocation of run-time size and a copy of a storage
// array. One AVM value holds at most 4,096 bytes (127 words of an array), so such an object lives in the modelled
// memory wherever it is created: as a modifier's argument, a branch of a conditional, a component of a tuple, an
// argument of a struct constructor, an element of an inline array, the base of `.length` or of an index.

contract AllocationBase {
    uint256 public got;
    constructor(uint256[] memory a) { a[a.length - 1] = 9; got = a.length * 10 + a[a.length - 1]; }
}

contract FreshAllocations is AllocationBase {
    struct Holder { uint256 id; uint256[] items; }
    uint256 seen;
    uint256[] stored;
    uint256[][] table;

    constructor() AllocationBase(new uint256[](130)) {}

    modifier fill(uint256[] memory a) { a[a.length - 1] = 9; seen = a.length * 10 + a[a.length - 1]; _; }
    modifier fillBytes(bytes memory b) { b[b.length - 1] = 0x09; seen = b.length * 10 + uint8(b[b.length - 1]); _; }

    function sum(uint256[] memory a) internal pure returns (uint256) { return a.length * 10 + a[a.length - 1]; }
    function setLast(uint256[] memory a) internal pure returns (uint256[] memory) { a[a.length - 1] = 7; return a; }

    function modifierArgument(uint256 n) external fill(new uint256[](n)) returns (uint256) { return seen; }
    function modifierBytes(uint256 n) external fillBytes(new bytes(n)) returns (uint256) { return seen; }
    function modifierConditional(bool big, uint256 n) external fill(big ? new uint256[](n) : new uint256[](3)) returns (uint256) { return seen; }
    function conditional(bool big, uint256 n) external pure returns (uint256) {
        uint256[] memory a = big ? new uint256[](n) : new uint256[](3); a[a.length - 1] = 7; return sum(a);
    }
    function conditionalAssigned(bool big, uint256 n) external pure returns (uint256) {
        uint256[] memory a; a = big ? new uint256[](n) : new uint256[](3); a[a.length - 1] = 7; return sum(a);
    }
    function conditionalBytes(bool big, uint256 n) external pure returns (uint256) {
        bytes memory b = big ? new bytes(n) : new bytes(3); b[b.length - 1] = 0x07; return b.length * 10 + uint8(b[b.length - 1]);
    }
    function conditionalArgument(bool big, uint256 n) external pure returns (uint256) {
        return sum(setLast(big ? new uint256[](n) : new uint256[](3)));
    }
    function conditionalReturned(bool big, uint256 n) internal pure returns (uint256[] memory) {
        return big ? new uint256[](n) : new uint256[](3);
    }
    function conditionalReturn(bool big, uint256 n) external pure returns (uint256) {
        uint256[] memory a = conditionalReturned(big, n); a[a.length - 1] = 7; return sum(a);
    }
    function nestedConditional(uint256 pick, uint256 n) external pure returns (uint256) {
        uint256[] memory a = pick == 0 ? new uint256[](3) : (pick == 1 ? new uint256[](n) : new uint256[](5));
        a[a.length - 1] = 7; return sum(a);
    }
    function tupleDeclared(uint256 n) external pure returns (uint256) {
        (uint256[] memory a, uint256 k) = (new uint256[](n), 1); a[a.length - 1] = 7; return sum(a) + k * 100000;
    }
    function tupleAssigned(uint256 n) external pure returns (uint256) {
        uint256[] memory a; uint256 k; (a, k) = (new uint256[](n), 1); a[a.length - 1] = 7; return sum(a) + k * 100000;
    }
    function inlineArray(uint256 n) external pure returns (uint256) {
        uint256[][2] memory pair = [new uint256[](n), new uint256[](3)]; pair[0][n - 1] = 7; return sum(pair[0]);
    }
    function directArgument(uint256 n) external pure returns (uint256) { return sum(setLast(new uint256[](n))); }
    function memberConditional(bool big, uint256 n) external pure returns (uint256) {
        Holder memory h; h.items = big ? new uint256[](n) : new uint256[](3); h.items[h.items.length - 1] = 7; return sum(h.items);
    }
    function constructedConditional(bool big, uint256 n) external pure returns (uint256) {
        Holder memory h = Holder(1, big ? new uint256[](n) : new uint256[](3)); h.items[h.items.length - 1] = 7; return sum(h.items);
    }
    function storageOrFresh(bool fromStorage) external returns (uint256) {
        delete stored; for (uint256 i = 0; i < 130; i++) stored.push(i + 1);
        uint256[] memory a = fromStorage ? stored : new uint256[](3); a[a.length - 1] = 7; return sum(a);
    }
    function stores(uint256 n) external returns (uint256) {
        delete table; table.push(new uint256[](n)); table[0][n - 1] = 7; return table[0].length * 10 + table[0][n - 1];
    }
    function baseArgument() external view returns (uint256) { return got; }
}

/// Allocations of run-time size whose consumer is storage, an external return or another expression.
contract AllocationConsumers {
    struct Holder { uint256 id; uint256[] items; }
    uint256[] stored;
    uint256[][] table;
    bytes storedBytes;
    Holder holder;
    mapping(uint256 => uint256[]) m;

    function sum(uint256[] memory a) internal pure returns (uint256) { return a.length * 10 + a[a.length - 1]; }

    function assignLocal(uint256 n) external returns (uint256) {
        uint256[] memory a = new uint256[](n); a[n - 1] = 7; stored = a; return stored.length * 10 + stored[n - 1];
    }
    function assignFresh(uint256 n) external returns (uint256) {
        stored = new uint256[](n); return stored.length * 10 + stored[n - 1];
    }
    function pushLocal(uint256 n) external returns (uint256) {
        delete table; uint256[] memory a = new uint256[](n); a[n - 1] = 7; table.push(a); return table[0].length * 10 + table[0][n - 1];
    }
    function pushFresh(uint256 n) external returns (uint256) {
        delete table; table.push(new uint256[](n)); return table[0].length * 10 + table[0][n - 1];
    }
    function elementFresh(uint256 n) external returns (uint256) {
        delete table; table.push(); table[0] = new uint256[](n); return table[0].length * 10 + table[0][n - 1];
    }
    function mappingFresh(uint256 n) external returns (uint256) {
        m[1] = new uint256[](n); return m[1].length * 10 + m[1][n - 1];
    }
    function memberFresh(uint256 n) external returns (uint256) {
        holder.items = new uint256[](n); return holder.items.length * 10 + holder.items[n - 1];
    }
    function structFresh(uint256 n) external returns (uint256) {
        holder = Holder(1, new uint256[](n)); return holder.items.length * 10 + holder.id;
    }
    function bytesFresh(uint256 n) external returns (uint256) {
        storedBytes = new bytes(n); return storedBytes.length;
    }
    function lengthOf(uint256 n) external pure returns (uint256) { return (new uint256[](n)).length; }
    function elementOf(uint256 n) external pure returns (uint256) { return (new uint256[](n))[n - 1] + n; }
    function compared(uint256 n) external pure returns (bool) {
        return keccak256(abi.encode(new uint256[](n))) == keccak256(abi.encode(new uint256[](n)));
    }
    function loopFresh(uint256 n) external pure returns (uint256) {
        uint256 total;
        for (uint256 i = 0; i < 3; i++) { uint256[] memory a = new uint256[](n); a[n - 1] = i + 1; total += sum(a); }
        return total;
    }
}

/// More places where a memory object of unknown size is created inside another expression.
contract StorageCopies {
    struct Holder { uint256 id; uint256[] items; }
    struct Two { uint256[] a; uint256[] b; }
    uint256[] stored;
    uint256 seen;

    modifier fill(uint256[] memory a) { a[a.length - 1] = 9; seen = a.length * 10 + a[a.length - 1]; _; }
    function load(uint256 n) internal { delete stored; for (uint256 i = 0; i < n; i++) stored.push(i + 1); }
    function sum(uint256[] memory a) internal pure returns (uint256) { return a.length * 10 + a[a.length - 1] % 10; }

    function structFromStorage() external returns (uint256) { load(130); Holder memory h = Holder(1, stored); return sum(h.items); }
    function structFromEither(bool big) external returns (uint256) {
        load(130); Holder memory h = Holder(1, big ? stored : new uint256[](3)); return sum(h.items);
    }
    function structTwo(uint256 n) external pure returns (uint256) {
        Two memory t = Two(new uint256[](n), new uint256[](3)); t.a[n - 1] = 7; return sum(t.a) + t.b.length * 100000;
    }
    function inlineConditional(bool big, uint256 n) external pure returns (uint256) {
        uint256[][2] memory pair = [big ? new uint256[](n) : new uint256[](3), new uint256[](2)];
        pair[0][pair[0].length - 1] = 7; return sum(pair[0]);
    }
    function inlineStorage() external returns (uint256) {
        load(130); uint256[][2] memory pair = [stored, new uint256[](2)]; return sum(pair[0]);
    }
    function tupleConditional(bool big, uint256 n) external pure returns (uint256) {
        (uint256[] memory a, uint256 k) = (big ? new uint256[](n) : new uint256[](3), 1); a[a.length - 1] = 7; return sum(a) + k * 100000;
    }
    function tupleStorage() external returns (uint256) {
        load(130); (uint256[] memory a, uint256 k) = (stored, 1); return sum(a) + k * 100000;
    }
    function tupleAssignStorage() external returns (uint256) {
        load(130); uint256[] memory a; uint256 k; (a, k) = (stored, 1); return sum(a) + k * 100000;
    }
    function tupleAssignConditional(bool big) external returns (uint256) {
        load(130); uint256[] memory a; uint256 k; (a, k) = (big ? stored : new uint256[](3), 1); return sum(a) + k * 100000;
    }
    function modifierEither(bool big) external returns (uint256) { load(130); return viaEither(big); }
    function viaEither(bool big) internal fill(big ? stored : new uint256[](3)) returns (uint256) { return seen; }
    function modifierStorage() external returns (uint256) { load(130); return viaModifier(); }
    function viaModifier() internal fill(stored) returns (uint256) { return seen; }
    function argumentStorage() external returns (uint256) { load(130); return sum(stored); }
    function conditionalStorageTwo(bool first) external returns (uint256) {
        load(130); uint256[] memory a = first ? stored : stored; return sum(a);
    }
    function returnedStorage() internal view returns (uint256[] memory) { return stored; }
    function returnStorage() external returns (uint256) { load(130); uint256[] memory a = returnedStorage(); return sum(a); }
    function castBytes(uint256 n) external pure returns (uint256) { string memory s = string(new bytes(n)); return bytes(s).length; }
    function conditionalCast(bool big, uint256 n) external pure returns (uint256) {
        string memory s = big ? string(new bytes(n)) : "abc"; return bytes(s).length;
    }
    function compoundLength(bool big, uint256 n) external pure returns (uint256) { return (big ? new uint256[](n) : new uint256[](3)).length; }
    function whileFresh(uint256 n) external pure returns (uint256) {
        uint256[] memory a; uint256 i;
        while (i < 2) { a = i == 0 ? new uint256[](3) : new uint256[](n); i++; }
        a[a.length - 1] = 7; return sum(a);
    }
}

/// A storage array of 130 elements copied into a part of a memory object, and other destinations.
contract StorageCopyDestinations {
    struct Holder { uint256 id; uint256[] items; }
    uint256[] stored;
    uint256[][] table;
    Holder holder;

    function load(uint256 n) internal { delete stored; for (uint256 i = 0; i < n; i++) stored.push(i + 1); }
    function sum(uint256[] memory a) internal pure returns (uint256) { return a.length * 10 + a[a.length - 1] % 10; }

    function memberFromStorage() external returns (uint256) { load(130); Holder memory h; h.items = stored; return sum(h.items); }
    function elementFromStorage() external returns (uint256) {
        load(130); uint256[][] memory aa = new uint256[][](2); aa[1] = stored; return sum(aa[1]);
    }
    function tupleMember() external returns (uint256) {
        load(130); Holder memory h; uint256 k; (h.items, k) = (stored, 1); return sum(h.items) + k * 100000;
    }
    function tupleElement() external returns (uint256) {
        load(130); uint256[][] memory aa = new uint256[][](2); uint256 k; (aa[1], k) = (stored, 1); return sum(aa[1]) + k * 100000;
    }
    function memberFromLocal(uint256 n) external pure returns (uint256) {
        uint256[] memory a = new uint256[](n); a[n - 1] = 7; Holder memory h; h.items = a; return sum(h.items);
    }
    function structFromStorageStruct() external returns (uint256) {
        load(130); holder.id = 3; holder.items = stored; Holder memory h = holder; return sum(h.items) + h.id * 100000;
    }
    function storageToStorage() external returns (uint256) {
        load(130); delete table; table.push(stored); return table[0].length * 10 + table[0][129] % 10;
    }
    function returnTuple() internal view returns (uint256[] memory, uint256) { return (stored, 1); }
    function tupleReturned() external returns (uint256) {
        load(130); (uint256[] memory a, uint256 k) = returnTuple(); return sum(a) + k * 100000;
    }
    function ternaryMember(bool big) external returns (uint256) {
        load(130); Holder memory h; h.items = big ? stored : new uint256[](3); return sum(h.items);
    }
}

/// A storage array reached through a function's storage result.
contract StorageResults {
    struct Holder { uint256 id; uint256[] items; }
    uint256[] stored;
    uint256[][] table;
    Holder[] holders;

    function load(uint256 n) internal { delete stored; for (uint256 i = 0; i < n; i++) stored.push(i + 1); }
    function sum(uint256[] memory a) internal pure returns (uint256) { return a.length * 10 + a[a.length - 1] % 10; }
    function pointer() internal view returns (uint256[] storage) { return stored; }
    function both() internal view returns (uint256[] storage, uint256) { return (stored, 1); }
    function returnsPointer() internal view returns (uint256[] memory) { return pointer(); }
    function returnsBoth() internal view returns (uint256[] memory, uint256) { return both(); }

    function returnPointer() external returns (uint256) { load(130); uint256[] memory a = returnsPointer(); return sum(a); }
    function returnBoth() external returns (uint256) {
        load(130); (uint256[] memory a, uint256 k) = returnsBoth(); return sum(a) + k * 100000;
    }
    function declaredFromCall() external returns (uint256) { load(130); uint256[] memory a = pointer(); return sum(a); }
    function assignedFromCall() external returns (uint256) { load(130); uint256[] memory a; a = pointer(); return sum(a); }
    function tupleFromCall() external returns (uint256) {
        load(130); (uint256[] memory a, uint256 k) = both(); return sum(a) + k * 100000;
    }
    function memberFromCall() external returns (uint256) { load(130); Holder memory h; h.items = pointer(); return sum(h.items); }
    function argumentFromCall() external returns (uint256) { load(130); return sum(pointer()); }
    function nestedStorage() external returns (uint256) {
        load(130); delete table; table.push(stored); table.push();
        uint256[][] memory t = table; return sum(t[0]) + t.length * 100000;
    }
    function structArrayStorage() external returns (uint256) {
        load(130); delete holders; holders.push(); holders[0].id = 3; holders[0].items = stored;
        Holder[] memory hs = holders; return sum(hs[0].items) + hs[0].id * 100000;
    }
}

/// Allocations of a constant size on both sides of what one value holds: 4,096 bytes, 127 words.
contract BoundaryAllocations {
    uint256 seen;

    modifier fill(uint256[] memory a) { a[a.length - 1] = 9; seen = a.length * 10 + a[a.length - 1]; _; }
    function sum(uint256[] memory a) internal pure returns (uint256) { return a.length * 10 + a[a.length - 1]; }
    function size(bytes memory b) internal pure returns (uint256) { return b.length * 10 + uint8(b[b.length - 1]); }

    function tupleBytesFits() external pure returns (uint256) {
        (bytes memory b, uint256 k) = (new bytes(4096), 1); b[4095] = 0x07; return size(b) + k * 100000;
    }
    function tupleBytesOver() external pure returns (uint256) {
        (bytes memory b, uint256 k) = (new bytes(4097), 1); b[4096] = 0x07; return size(b) + k * 100000;
    }
    function tupleWordsFits() external pure returns (uint256) {
        (uint256[] memory a, uint256 k) = (new uint256[](127), 1); a[126] = 7; return sum(a) + k * 100000;
    }
    function tupleWordsOver() external pure returns (uint256) {
        (uint256[] memory a, uint256 k) = (new uint256[](128), 1); a[127] = 7; return sum(a) + k * 100000;
    }
    function conditionalBytesFits(bool big) external pure returns (uint256) {
        bytes memory b = big ? new bytes(4096) : new bytes(3); b[b.length - 1] = 0x07; return size(b);
    }
    function conditionalBytesOver(bool big) external pure returns (uint256) {
        bytes memory b = big ? new bytes(4097) : new bytes(3); b[b.length - 1] = 0x07; return size(b);
    }
    function conditionalWordsFits(bool big) external pure returns (uint256) {
        uint256[] memory a = big ? new uint256[](127) : new uint256[](3); a[a.length - 1] = 7; return sum(a);
    }
    function conditionalWordsOver(bool big) external pure returns (uint256) {
        uint256[] memory a = big ? new uint256[](128) : new uint256[](3); a[a.length - 1] = 7; return sum(a);
    }
    function modifierWordsFits() external fill(new uint256[](127)) returns (uint256) { return seen; }
    function modifierWordsOver() external fill(new uint256[](128)) returns (uint256) { return seen; }
    function lengthFits() external pure returns (uint256) { return (new uint256[](127)).length + (new bytes(4096)).length; }
    function lengthOver() external pure returns (uint256) { return (new uint256[](128)).length + (new bytes(4097)).length; }
}

/// A public library function owns a copy of each memory argument: the copy is made memory to memory.
library Copies {
    struct Pair { uint256 a; uint256 b; }
    function last(uint256[] memory a, uint256 n) public pure returns (uint256) {
        a[0] = 9; return a.length * 10 + a[a.length - 1] % 10 + n * 1000000;
    }
    function size(bytes memory b, uint256 n) public pure returns (uint256) {
        b[0] = 0x09; return b.length * 10 + uint8(b[b.length - 1]) + n * 1000000;
    }
    function both(Pair memory p, uint256 n) public pure returns (uint256) { p.a = 9; return p.a * 10 + p.b + n * 1000000; }
    function nested(uint256[][] memory t, uint256 n) public pure returns (uint256) {
        t[0][0] = 9; return t.length * 10 + t[1].length + n * 1000000;
    }
    /// Only called with arguments that have a bound.
    function small(uint256[] memory a) public pure returns (uint256) { a[0] = 9; return a.length * 10 + a[a.length - 1]; }
}

contract LibraryCopies {
    using Copies for uint256[];

    uint256[] stored;
    uint256 c;

    function load(uint256 n) internal { delete stored; for (uint256 i = 0; i < n; i++) stored.push(i + 1); }
    function next() internal returns (uint256) { return ++c; }

    function words(uint256 n) external returns (uint256) {
        c = 0; uint256[] memory a = new uint256[](n); a[0] = 3; a[n - 1] = 7;
        return Copies.last(a, next()) + a[0] * 100000;
    }
    function wordsAlone(uint256 n) external pure returns (uint256) {
        uint256[] memory a = new uint256[](n); a[0] = 3; a[n - 1] = 7; return Copies.last(a, 1) + a[0] * 100000;
    }
    function wordsBound(uint256 n) external returns (uint256) {
        c = 0; uint256[] memory a = new uint256[](n); a[0] = 3; a[n - 1] = 7; return a.last(next()) + a[0] * 100000;
    }
    function wordsFresh(uint256 n) external returns (uint256) { c = 0; return Copies.last(new uint256[](n), next()); }
    function wordsStored() external returns (uint256) { load(130); c = 0; return Copies.last(stored, next()) + stored[0] * 100000; }
    function byteString(uint256 n) external returns (uint256) {
        c = 0; bytes memory b = new bytes(n); b[0] = 0x03; b[n - 1] = 0x07; return Copies.size(b, next()) + uint8(b[0]) * 100000;
    }
    function pair() external returns (uint256) {
        c = 0; Copies.Pair memory p = Copies.Pair(3, 4); return Copies.both(p, next()) + p.a * 100000;
    }
    function nestedArrays() external returns (uint256) {
        c = 0; uint256[][] memory t = new uint256[][](2); t[0] = new uint256[](2); t[1] = new uint256[](3); t[0][0] = 3;
        return Copies.nested(t, next()) + t[0][0] * 100000;
    }
    function smallFresh() external pure returns (uint256) { return Copies.small(new uint256[](3)); }
    function smallLocal() external pure returns (uint256) {
        uint256[] memory a = new uint256[](3); a[0] = 3; a[2] = 7; return Copies.small(a) + a[0] * 100000;
    }
}
