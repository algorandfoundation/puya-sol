// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

/// The order in which `emit` evaluates its arguments, and when an indexed argument of a reference type is
/// hashed: every function emits one event whose arguments change what a later one reads.
contract LegacyIndexedEventOrder {
    struct Pair { uint256 x; uint256 y; }

    event MemoryArray(uint256[] indexed a, uint256 n);
    event ArrayLast(uint256 n, uint256[] indexed a);
    event Text(string indexed s, uint256 n);
    event TextTwice(string indexed s, string t, uint256 n);
    event Blob(bytes indexed b, uint256 n);
    event Record(Pair indexed p, uint256 n);
    event Two(uint256 indexed a, uint256 indexed b, uint256 c);
    event Three(uint256 indexed a, uint256 indexed b, uint256 indexed c);
    event Mixed(uint256 a, uint256 indexed b, uint256 c, uint256 indexed d);
    event Unnamed(uint256 indexed a, uint256 indexed b, uint256 c) anonymous;
    event Plain(uint256 a, uint256 b, uint256 c);

    uint256 counter;
    string text;
    Pair pair;
    uint256[] numbers;

    function next() internal returns (uint256) { return ++counter; }
    function same(uint256[] memory a) internal pure returns (uint256[] memory) { return a; }
    function change(uint256[] memory a) internal pure returns (uint256) { a[0] = 9; return 5; }
    function changeBlob(bytes memory b) internal pure returns (uint256) { b[0] = 0x09; return 5; }
    function setText() internal returns (uint256) { text = "abcdef"; return 5; }
    function setPair() internal returns (uint256) { pair.x = 50; return 5; }
    function grow() internal returns (uint256) { numbers.push(7); return 5; }
    function one() internal pure returns (uint256[] memory a) { a = new uint256[](1); a[0] = 1; }

    function memoryArrayCall() external returns (uint256) {
        uint256[] memory a = one(); emit MemoryArray(same(a), change(a)); return a[0];
    }
    function memoryArrayVariable() external returns (uint256) {
        uint256[] memory a = one(); emit MemoryArray(a, change(a)); return a[0];
    }
    function memoryArrayLast() external returns (uint256) {
        uint256[] memory a = one(); emit ArrayLast(change(a), a); return a[0];
    }
    function memoryBlob() external returns (uint256) {
        bytes memory b = hex"0102"; emit Blob(b, changeBlob(b)); return uint8(b[0]);
    }
    function storageText() external returns (uint256) {
        text = "ab"; emit Text(text, setText()); return bytes(text).length;
    }
    function storageTextTwice() external returns (uint256) {
        text = "ab"; emit TextTwice(text, text, setText()); return bytes(text).length;
    }
    function storageRecord() external returns (uint256) {
        pair = Pair(1, 2); emit Record(pair, setPair()); return pair.x;
    }
    function storageArray() external returns (uint256) {
        delete numbers; numbers.push(1); emit MemoryArray(numbers, grow()); return numbers.length;
    }
    function storageArrayLast() external returns (uint256) {
        delete numbers; numbers.push(1); emit ArrayLast(grow(), numbers); return numbers.length;
    }
    function two() external returns (uint256) { counter = 0; emit Two(next(), next(), next()); return counter; }
    function three() external returns (uint256) { counter = 0; emit Three(next(), next(), next()); return counter; }
    function mixed() external returns (uint256) { counter = 0; emit Mixed(next(), next(), next(), next()); return counter; }
    function unnamed() external returns (uint256) { counter = 0; emit Unnamed(next(), next(), next()); return counter; }
    function plain() external returns (uint256) { counter = 0; emit Plain(next(), next(), next()); return counter; }
    function named() external returns (uint256) {
        counter = 0; emit Two({c: next(), b: next(), a: next()}); return counter;
    }
    function namedMixed() external returns (uint256) {
        counter = 0; emit Mixed({d: next(), c: next(), b: next(), a: next()}); return counter;
    }
    function readThenStep() external returns (uint256) { counter = 0; emit Two(counter, next(), next()); return counter; }
    function stepThenRead() external returns (uint256) { counter = 0; emit Mixed(next(), counter, next(), counter); return counter; }
}
