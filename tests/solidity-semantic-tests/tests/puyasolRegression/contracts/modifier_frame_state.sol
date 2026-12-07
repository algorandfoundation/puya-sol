// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

/// What the layers of a function under modifiers share, beyond what its body assigns. solc's legacy pipeline
/// compiles a function and its modifiers into one frame: a parameter or result assigned anywhere in it is what
/// every later step finds. IR makes one function per layer: an assignment reaches the layers below it, and each
/// run of a repeated body starts from the layer's inputs. On both, every layer and every run refers to the same
/// memory objects. `trace` records one digit per modifier entry.
struct Pair {
    uint256 a;
    uint256 b;
}

/// A parameter or result assigned in a modifier's argument.
contract ArgumentWrites {
    uint256 public trace;
    uint256 runs;
    modifier twice() {
        runs = 0;
        _;
        _;
    }
    modifier takes(uint256 k) {
        trace = trace * 10 + (k % 10);
        _;
    }
    modifier takesArray(uint256[] memory m) {
        trace = trace * 10 + m.length;
        _;
    }
    modifier takesBytes(bytes memory m) {
        trace = trace * 10 + m.length;
        _;
    }
    function reset() external {
        trace = 0;
        runs = 0;
    }
    function grow(uint256[] memory x) internal pure returns (uint256[] memory y) {
        y = new uint256[](x.length + 1);
    }

    // The assigning modifier is the inner one: every entry into it assigns again.
    function inner(uint256 a) external twice takes(a = a + 1) returns (uint256) {
        return a;
    }
    function innerIncrement(uint256 a) external twice takes(a++) returns (uint256) {
        return a;
    }
    function innerResult(uint256 a) external twice takes(r += a) returns (uint256 r) {
        r += 1;
    }
    function innerRepoint(uint256[] memory x, uint256[] memory y) external twice takesArray(x = y) returns (uint256 r) {
        r = r * 10 + x[0];
        y = new uint256[](1);
        y[0] = 7;
    }
    function innerGrow(uint256[] memory x) external twice takesArray(x = grow(x)) returns (uint256) {
        return x.length;
    }
    function innerBytes(bytes memory b) external twice takesBytes(b = bytes.concat(b, b)) returns (uint256) {
        return b.length;
    }
    function innerReadsBodyWrite(uint256 a) external twice takes(a) returns (uint256 r) {
        r = r * 10 + a;
        a += 2;
    }
    // The assigning modifier is the outer one: the layers below it get the assigned value.
    function outer(uint256 a) external takes(a = a + 1) twice returns (uint256 r) {
        r = r * 10 + a;
    }
    function outerNarrow(uint8 a) external takes(a = a + 1) twice returns (uint256 r) {
        r = r * 10 + a;
    }
    function outerSigned(int16 a) external takes(uint256(int256(a = a - 1) + 20)) twice returns (uint256 r) {
        r = r * 100 + uint256(int256(a) + 20);
    }
    function outerFlag(bool a) external takes((a = !a) ? 1 : 0) twice returns (uint256 r) {
        r = r * 10 + (a ? 1 : 0);
    }
    function outerGrow(uint256[] memory x) external takesArray(x = grow(x)) twice returns (uint256 r) {
        r = r * 10 + x.length;
    }
    function outerBytes(bytes memory b) external takesBytes(b = bytes.concat(b, b)) twice returns (uint256 r) {
        r = r * 10 + b.length;
    }
    function outerTwo(uint256 a, uint256 b) external takes(a = b) takes(b = a + 1) twice returns (uint256 r) {
        r = r * 100 + a * 10 + b;
    }
    // Without a repeated body.
    function once(uint256 a) external takes(a = a + 1) returns (uint256) {
        return a;
    }
    function onceTwoModifiers(uint256 a) external takes(a = a + 1) takes(a = a + 1) returns (uint256) {
        return a;
    }
    function onceResult(uint256 a) external takes(r = a) returns (uint256 r) {
        r += 1;
    }
}

/// A write through a memory parameter by one run of a repeated body is what the next run reads.
contract SharedWrites {
    uint256 runs;
    modifier twice() {
        runs = 0;
        _;
        _;
    }
    modifier stopFirst() {
        if (runs == 0) {
            runs = 1;
            return;
        }
        _;
    }
    function member(Pair memory p) external twice returns (uint256 r) {
        r = r * 10 + p.a;
        p.a += 1;
    }
    function element(uint256[2] memory f) external twice returns (uint256 r) {
        r = r * 10 + f[0];
        f[0] += 1;
    }
    function dynamicElement(uint256[] memory x) external twice returns (uint256 r) {
        r = r * 10 + x[0];
        x[0] += 1;
    }
    function nestedElement(uint256[][] memory n) external twice returns (uint256 r) {
        r = r * 10 + n[0][0];
        n[0][0] += 1;
    }
    function byteOf(bytes memory b) external twice returns (uint256 r) {
        r = r * 256 + uint8(b[0]);
        b[0] = bytes1(uint8(b[0]) + 1);
    }
    function byteOfString(string memory s) external twice returns (uint256 r) {
        r = r * 256 + uint8(bytes(s)[0]);
        bytes(s)[0] = bytes1(uint8(bytes(s)[0]) + 1);
    }
    function bump(bytes memory b) internal pure {
        b[0] = bytes1(uint8(b[0]) + 1);
    }
    function byHelper(bytes memory b) external twice returns (uint256 r) {
        r = r * 256 + uint8(b[0]);
        bump(b);
    }
    function thenResult(bytes memory b) external twice returns (bytes memory o) {
        b[0] = bytes1(uint8(b[0]) + 1);
        o = b;
    }
    function inner(bytes memory b) internal twice returns (uint256 r) {
        r = r * 256 + uint8(b[0]);
        b[0] = bytes1(uint8(b[0]) + 1);
    }
    function internalByte(bytes memory b) external returns (uint256 r, bytes memory o) {
        r = inner(b);
        o = b;
    }
    // A modifier that returns before its placeholder on the first entry; the same modifier twice.
    function innerStops(uint256 a) external twice stopFirst returns (uint256 r) {
        r = r * 10 + a;
        a += 1;
    }
    function twiceTwice(uint256 a) external twice twice returns (uint256 r) {
        r = r * 10 + a;
        a += 1;
    }
}

/// The same in a program that also holds inline assembly.
contract SharedWritesAssembly {
    uint256 runs;
    modifier twice() {
        runs = 0;
        _;
        _;
    }
    function byteOf(bytes memory b) external twice returns (uint256 r) {
        r = r * 256 + uint8(b[0]);
        b[0] = bytes1(uint8(b[0]) + 1);
    }
    function dynamicElement(uint256[] memory x) external twice returns (uint256 r) {
        r = r * 10 + x[0];
        x[0] += 1;
    }
    function wordInAssembly(uint256[] memory x) external twice returns (uint256 r) {
        r = r * 10 + x[0];
        assembly {
            mstore(add(x, 32), add(mload(add(x, 32)), 1))
        }
    }
    function byteInAssembly(bytes memory b) external twice returns (uint256 r) {
        r = r * 256 + uint8(b[0]);
        assembly {
            mstore8(add(b, 32), 9)
        }
    }
}
