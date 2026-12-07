// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

/// Memory results written after the body returned. solc binds a result to the returned reference and reads it
/// when the function exits, so a modifier that writes the object after its placeholder changes what is returned.

struct Bag {
    uint256[] items;
    uint64 tag;
}

struct Price {
    uint256 value;
    uint8 decimals;
}
struct Quote {
    uint256 amount;
    uint256 index;
    Price price;
}
struct Note {
    bytes32 sender;
    uint16 chain;
    bytes payload;
    uint64 level;
    bytes extra;
}

library Quotes {
    function make(uint256 n) external pure returns (Quote memory) {
        return Quote(n, n + 1, Price(n + 2, 8));
    }
}

abstract contract Hooks {
    modifier hook(uint256[] memory m) virtual {
        _;
    }
}

contract LateWrittenResults is Hooks {
    // Writers: code after the placeholder that reaches a memory object.
    modifier bump(uint256[] memory m) {
        _;
        m[0] = 99;
    }
    modifier bumpBytes(bytes memory b) {
        _;
        b[0] = 0x7a;
    }
    modifier bumpBag(Bag memory g) {
        _;
        g.items[0] = 77;
        g.tag = 5;
    }
    modifier bumpThrough(uint256[] memory m) {
        _;
        write(m, 55);
    }
    modifier bumpInBranch(uint256[] memory m, bool run) {
        if (run) {
            _;
        }
        m[0] = 31;
    }
    modifier poke(uint256 pointer) {
        _;
        assembly {
            mstore(pointer, 66)
        }
    }
    modifier hook(uint256[] memory m) override {
        _;
        m[0] = 88;
    }
    // One modifier stores where the array is, another writes there after the body: neither holds both.
    uint256 stashed;
    modifier stash(uint256[] memory m) {
        assembly {
            sstore(stashed.slot, m)
        }
        _;
    }
    modifier pokeStashed() {
        _;
        assembly {
            mstore(add(sload(stashed.slot), 32), 44)
        }
    }
    // The write is in a function that the code after the placeholder calls.
    modifier pokeThrough(uint256 pointer) {
        _;
        storeAt(pointer, 33);
    }
    // A lock: its code after the body writes storage only.
    uint256 public lockState = 1;
    modifier locked() {
        enter();
        _;
        leave();
    }
    modifier inState(uint256 state) {
        require(lockState == state, "state");
        _;
    }
    // Nothing runs after the body.
    modifier guard(uint256[] memory m) {
        require(m.length > 0, "empty");
        _;
    }
    // Code runs after the body and writes no memory.
    uint256 public calls;
    modifier counted() {
        _;
        calls += 1;
    }

    function write(uint256[] memory m, uint256 v) internal pure {
        m[0] = v;
    }
    function storeAt(uint256 pointer, uint256 v) internal pure {
        assembly {
            mstore(pointer, v)
        }
    }
    function enter() private {
        require(lockState == 1, "locked");
        lockState = 2;
    }
    function leave() private {
        lockState = 1;
    }
    function makeQuote(uint256 n) internal pure returns (Quote memory q) {
        q.amount = n;
        q.index = n + 1;
        q.price = Price(n + 2, 8);
    }
    function firstWord(uint256[] memory m) internal pure returns (uint256 p) {
        assembly {
            p := add(m, 32)
        }
    }

    function viaLocal(uint256[] memory x) external pure bump(x) returns (uint256[] memory) {
        uint256[] memory y = x;
        return y;
    }
    function viaConditional(uint256[] memory x, bool pick) external pure bump(x) returns (uint256[] memory) {
        uint256[] memory other = new uint256[](1);
        return pick ? x : other;
    }
    function bytesResult(bytes memory b) external pure bumpBytes(b) returns (bytes memory) { return b; }
    function stringResult(bytes memory b) external pure bumpBytes(b) returns (string memory) { return string(b); }
    function bagResult(Bag memory g) external pure bumpBag(g) returns (Bag memory) { return g; }
    function memberResult(Bag memory g) external pure bumpBag(g) returns (uint256[] memory, uint64) {
        return (g.items, g.tag);
    }
    function elementResult(uint256[] memory x) external pure bump(x) returns (uint256[] memory) {
        uint256[][] memory grid = new uint256[][](2);
        grid[1] = x;
        return grid[1];
    }
    function throughCall(uint256[] memory x) external pure bumpThrough(x) returns (uint256[] memory) { return x; }
    function inBranch(uint256[] memory x, bool run) external pure bumpInBranch(x, run) returns (uint256[] memory) {
        return x;
    }
    function rawWrite(uint256[] memory x) external pure poke(firstWord(x)) returns (uint256[] memory) { return x; }
    function inherited(uint256[] memory x) external pure hook(x) returns (uint256[] memory) { return x; }
    function twoModifiers(uint256[] memory x) external pure guard(x) bump(x) returns (uint256[] memory) { return x; }
    function earlyReturn(uint256[] memory x, bool early) external pure bump(x) returns (uint256[] memory) {
        if (early) return x;
        uint256[] memory fresh = new uint256[](2);
        fresh[1] = x[1];
        return fresh;
    }
    function inLoop(uint256[] memory x) external pure bump(x) returns (uint256[] memory, uint256) {
        for (uint256 i = 0; i < x.length; ++i) {
            if (x[i] == 2) return (x, i);
        }
        return (x, type(uint256).max);
    }
    function twoNames(uint256[] memory x) external pure bump(x) returns (uint256[] memory, uint256[] memory) {
        return (x, x);
    }
    function publicOne(uint256[] memory x) public pure bump(x) returns (uint256[] memory) { return x; }
    function viaPublic(uint256[] memory x) external pure returns (uint256[] memory, uint256) {
        uint256[] memory y = publicOne(x);
        return (y, x[0]);
    }

    // Nested modifiers: all the code after the placeholders runs before the result is read.
    function handedOver(uint256[] memory x) external stash(x) pokeStashed returns (uint256[] memory) { return x; }
    function writtenByHelper(uint256[] memory x) external pure pokeThrough(firstWord(x)) returns (uint256[] memory) {
        return x;
    }
    function writerInTheMiddle(uint256[] memory x) external guard(x) bump(x) counted returns (uint256[] memory) {
        return x;
    }
    function twoWriters(uint256[] memory x, uint256[] memory y)
        external
        pure
        bump(x)
        bumpThrough(y)
        returns (uint256[] memory, uint256[] memory)
    {
        return (x, y);
    }
    function sameObjectTwice(uint256[] memory x) external pure bump(x) bumpThrough(x) returns (uint256[] memory) {
        return x;
    }

    // The contents at the return statement are the contents at the exit.
    function guarded(uint256[] memory x) external pure guard(x) returns (uint256[] memory) { return x; }
    function countedCall(uint256[] memory x) external counted returns (uint256[] memory) {
        x[0] = 7;
        return x;
    }
    function freshResult(uint256[] memory x) external pure bump(x) returns (uint256[] memory) {
        uint256[] memory fresh = new uint256[](2);
        fresh[0] = x[0];
        return fresh;
    }
    uint256[] stored = [1, 2, 3];
    function storageResult(uint256[] memory x) external view bump(x) returns (uint256[] memory, uint256[] memory) {
        return (stored, x);
    }

    // Under a lock: the result is read after the lock is released and is what the body returned.
    Quote kept = Quote(5, 6, Price(7, 8));
    function quoteUnderLock(uint256 n) external inState(1) locked returns (Quote memory) { return makeQuote(n); }
    function quoteLiteralUnderLock(uint256 n) external locked returns (Quote memory) {
        return Quote(n, n + 1, Price(n + 2, 8));
    }
    function quoteFromLibraryUnderLock(uint256 n) external inState(1) locked returns (Quote memory) {
        return Quotes.make(n);
    }
    function quoteFromStorageUnderLock() external locked returns (Quote memory) { return kept; }
    function noteUnderLock(bytes memory payload) external locked returns (Note memory) {
        return Note(bytes32(uint256(7)), 3, payload, 9, hex"0102");
    }
    function pairUnderLock(uint256 n) external locked returns (Quote memory, uint256[] memory, uint256) {
        uint256[] memory items = new uint256[](2);
        items[1] = n;
        return (makeQuote(n), items, lockState);
    }
}
