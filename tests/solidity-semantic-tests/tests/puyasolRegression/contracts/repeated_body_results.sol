// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

/// A modifier that runs the function's body more than once. solc's two pipelines differ here: legacy runs the
/// body over the function's own slots, so a parameter or result one run leaves is what the next run finds; IR
/// calls the body afresh, so each run gets the original arguments and the results the modifier was handed.
/// On both, the runs share the memory objects those refer to.
struct Pair {
    uint256 a;
    uint256 b;
}
enum Tone {
    Low,
    Mid,
    High
}

contract RepeatedBodyResults {
    uint256 runs;
    modifier twice() {
        runs = 0;
        _;
        _;
    }
    modifier again() {
        _;
        _;
    }
    modifier twiceWrite(uint256[] memory m) {
        runs = 0;
        _;
        m[0] = 99;
        _;
    }
    modifier looped(uint256 n) {
        runs = 0;
        for (uint256 i = 0; i < n; i++) {
            _;
        }
    }
    modifier bumpArg(uint256[] memory m) {
        _;
        m[0] = 99;
    }
    modifier stopAfterFirst(uint256[] memory m, bool stop) {
        runs = 0;
        _;
        if (stop) return;
        m[0] = 99;
        _;
    }

    // Unnamed value results, returned by the first run only.
    function valueUnnamed(uint256 n) external twice returns (uint256) {
        if (runs++ == 0) return n;
    }
    function valueSigned(int8 n) external twice returns (int8) {
        if (runs++ == 0) return n;
    }
    function valueFlag() external twice returns (bool) {
        if (runs++ == 0) return true;
    }
    function valueWord() external twice returns (bytes4) {
        if (runs++ == 0) return 0x01020304;
    }
    function valueTone() external twice returns (Tone) {
        if (runs++ == 0) return Tone.High;
    }
    function valuePair(uint256 n) external twice returns (uint256, bool) {
        if (runs++ == 0) return (n, true);
    }
    function valueBesideNamed(uint256 n) external twice returns (uint256, uint256 r) {
        if (runs++ == 0) return (n, n + 1);
    }
    function valueBesideMemory(uint256[] memory x) external twice returns (uint256[] memory, uint256) {
        if (runs++ == 0) return (x, 7);
    }
    function valueInLoop(uint256 n, uint256 times) external looped(times) returns (uint256) {
        if (runs++ == 0) return n;
    }

    // Unnamed memory results, returned by the first run only.
    function unnamedArray(uint256[] memory x) external twice returns (uint256[] memory) {
        if (runs++ == 0) return x;
    }
    function unnamedBytes(bytes memory b) external twice returns (bytes memory) {
        if (runs++ == 0) return b;
    }
    function unnamedStruct(uint256 n) external twice returns (Pair memory) {
        if (runs++ == 0) return Pair(n, n + 1);
    }
    function unnamedMixed(uint256[] memory x) external twice returns (uint256[] memory, uint256, uint256[] memory r) {
        if (runs++ == 0) return (x, 7, x);
    }

    // Named results the first run points somewhere else.
    function namedValue(uint256 n) external twice returns (uint256 r) {
        if (runs++ == 0) r = n;
    }
    function namedCounter(uint256 a) external twice returns (uint256 r) {
        r = a++;
    }
    function namedArray(uint256[] memory x) external twice returns (uint256[] memory r) {
        if (runs++ == 0) r = x;
    }
    function namedNew(uint256 n) external twice returns (uint256[] memory r) {
        if (runs++ == 0) r = new uint256[](n);
    }
    function namedBytes(bytes memory b) external twice returns (bytes memory r) {
        if (runs++ == 0) r = b;
    }
    function namedString() external twice returns (string memory r) {
        if (runs++ == 0) r = "abc";
    }
    function namedStruct(uint256 n) external twice returns (Pair memory r) {
        if (runs++ == 0) r = Pair(n, n + 1);
    }

    // Named results the first run writes through.
    function namedMember(uint256 n) external twice returns (Pair memory r) {
        if (runs++ == 0) r.a = n;
    }
    function namedFixedElement(uint256 n) external twice returns (uint256[2] memory r) {
        if (runs++ == 0) r[1] = n;
    }
    function namedElement(uint256[] memory x) external twice returns (uint256[] memory r) {
        if (runs++ == 0) {
            r = x;
            r[0] = 9;
        }
    }
    function writeThenPoint(uint256 n) external twice returns (Pair memory r) {
        if (runs++ == 0) {
            r.a = n;
            r = Pair(7, 8);
        }
    }
    function pointThenWrite(uint256 n) external twice returns (Pair memory r) {
        if (runs++ == 0) {
            r = Pair(7, 8);
            r.a = n;
        }
    }
    function secondRunWrites(uint256 n) external twice returns (Pair memory r) {
        if (runs++ == 0) r = Pair(7, 8);
        else r.b = n;
    }
    function resultAliasesParameter(uint256[] memory x) external twice returns (uint256[] memory r) {
        if (runs++ == 0) r = x;
        else x[0] = 9;
    }

    // Parameters.
    function parameterPointed(uint256[] memory x) external twice returns (uint256[] memory) {
        if (runs++ == 0) {
            x = new uint256[](1);
            x[0] = 5;
            return x;
        }
        x[0] += 1;
        return x;
    }
    function parameterWrittenThenPointed(uint256[] memory x) external twice returns (uint256[] memory) {
        if (runs++ == 0) {
            x[0] = 7;
            x = new uint256[](1);
        }
        return x;
    }
    function parameterWritten(uint256[] memory x) external twice returns (uint256[] memory) {
        x[0] += 1;
        return x;
    }

    // A write between the runs, through the modifier's own reference.
    function writtenBetween(uint256[] memory x) external twiceWrite(x) returns (uint256[] memory) {
        if (runs++ == 0) return x;
    }
    function writtenBetweenBoth(uint256[] memory x) external twiceWrite(x) returns (uint256[] memory) {
        x[1] += 10;
        return x;
    }

    // The body in a loop.
    function inLoop(uint256[] memory x, uint256 n) external looped(n) returns (uint256[] memory r) {
        if (runs++ == 0) r = x;
        else if (r.length > 0) r[0] += 1;
    }
    function inLoopUnnamed(uint256[] memory x, uint256 n) external looped(n) returns (uint256[] memory) {
        if (runs++ == 0) return x;
        x[0] += 1;
    }

    // Two repeating modifiers: four runs.
    function fourRuns(uint256[] memory x) external twice again returns (uint256[] memory r, uint256 count) {
        count += 1;
        if (runs++ == 1) r = x;
    }

    // An inner modifier whose argument the second run evaluates again.
    function innerArgument(uint256[] memory x) external twice bumpArg(x) returns (uint256[] memory) {
        if (runs++ == 0) {
            x = new uint256[](2);
            return x;
        }
        return x;
    }

    // A modifier that returns between the runs.
    function stopped(uint256[] memory x, bool stop) external stopAfterFirst(x, stop) returns (uint256[] memory) {
        x[1] += 10;
        return x;
    }

    // The repeated function called internally.
    function made(uint256 n) internal twice returns (uint256[] memory r, uint256) {
        if (runs++ == 0) {
            r = new uint256[](n);
            return (r, n);
        }
    }
    function viaInternal(uint256 n) external returns (uint256[] memory, uint256, uint256) {
        (uint256[] memory got, uint256 size) = made(n);
        return (got, size, got.length);
    }
}
