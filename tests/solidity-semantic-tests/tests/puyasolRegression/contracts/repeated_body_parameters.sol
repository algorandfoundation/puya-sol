// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

/// What a repeated body finds in its parameters, beyond repeated_body_results.sol: calldata parameters and
/// results, memory and storage parameters of more kinds, library functions, assignments in assembly, and
/// constructors. Legacy hands a parameter one run re-assigns to the next run; IR hands every run the argument.
struct Pair {
    uint256 a;
    uint256 b;
}

library Heads {
    modifier again() {
        _;
        _;
    }
    function head(uint256[] memory x) internal pure again returns (uint256 r) {
        r = r * 10 + x[0];
        x = new uint256[](1);
        x[0] = 7;
    }
}

contract RepeatedBodyParameters {
    uint256 runs;
    uint256 total;
    uint256[] sa;
    uint256[] sb;

    constructor() {
        sa.push(1);
        sb.push(2);
    }

    modifier twice() {
        runs = 0;
        _;
        _;
    }
    modifier fresh() {
        total = 0;
        _;
        _;
    }
    modifier counted(uint256 k) {
        total += k;
        _;
    }

    // A calldata parameter the body re-assigns, held as a value.
    function calldataArray(uint256[] calldata p) external twice returns (uint256 r) {
        r = r * 10 + p[0];
        p = p[1:];
    }
    function calldataBytes(bytes calldata b) external twice returns (bytes memory r) {
        r = bytes.concat(r, b[:1]);
        b = b[1:];
    }
    function calldataStruct(Pair calldata a, Pair calldata b) external twice returns (uint256 r) {
        r = r * 10 + a.a;
        a = b;
    }

    // The same held as calldata coordinates: the function has a calldata result, or assembly reads them.
    function calldataResult(uint256[] calldata p) external twice returns (uint256[] calldata r) {
        r = p;
        p = p[1:];
    }
    function calldataResultBytes(bytes calldata p) external twice returns (bytes calldata r) {
        r = p;
        p = p[1:];
    }
    function calldataResultString(string calldata p) external twice returns (string calldata r) {
        r = p;
        p = string(bytes(p)[1:]);
    }
    function calldataResultFirst(bytes calldata p) external twice returns (bytes calldata r) {
        r = p;
        if (runs++ == 0) p = p[1:];
    }
    function calldataResultUnnamed(bytes calldata p) external twice returns (bytes calldata) {
        bytes calldata q = p;
        p = p[1:];
        return q;
    }
    function calldataResultStruct(Pair calldata a, Pair calldata b) external twice returns (Pair calldata r) {
        r = a;
        a = b;
    }
    function sliced(uint256[] calldata p) internal twice returns (uint256[] calldata r) {
        r = p;
        p = p[1:];
    }
    function calldataInternal(uint256[] calldata p) external returns (uint256) {
        return sliced(p)[0];
    }
    function calldataLength(uint256[] calldata p) external twice returns (uint256 n) {
        uint256 length;
        assembly {
            length := p.length
        }
        n = n * 10 + length;
        p = p[1:];
    }

    // Calldata coordinates the body re-assigns, without a modifier.
    function resliced(uint256[] calldata p) external pure returns (uint256[] calldata r) {
        r = p;
        p = p[1:];
    }
    function reslicedFirst(uint256[] calldata p) external pure returns (uint256[] calldata r) {
        p = p[1:];
        r = p;
    }
    function reslicedLength(uint256[] calldata p) external pure returns (uint256 n, uint256 first) {
        p = p[1:];
        assembly {
            n := p.length
        }
        first = p[0];
    }

    // Memory, storage and value parameters of more kinds.
    function structParameter(Pair memory p) external twice returns (uint256 r) {
        r = r * 10 + p.a;
        p = Pair(7, 8);
    }
    function fixedParameter(uint256[2] memory p) external twice returns (uint256 r) {
        r = r * 10 + p[0];
        p = [uint256(7), 8];
    }
    function nestedParameter(uint256[][] memory p) external twice returns (uint256 r) {
        r = r * 10 + p.length;
        p = new uint256[][](3);
    }
    function head(uint256[] storage p) internal twice returns (uint256 r) {
        r = r * 10 + p[0];
        p = sb;
    }
    function storageParameter() external returns (uint256) {
        return head(sa);
    }
    function libraryParameter(uint256[] memory x) external pure returns (uint256) {
        return Heads.head(x);
    }
    function innerValue(uint256 n) external fresh counted(n) returns (uint256) {
        n += 10;
        return total;
    }

    // Assignments in assembly.
    function assemblyResult() external twice returns (uint256 r) {
        if (runs++ == 0) {
            assembly {
                r := 5
            }
        }
    }
    function assemblyParameter(uint256 n) external twice returns (uint256 r) {
        r = r * 10 + n;
        assembly {
            n := 7
        }
    }
    function assemblyPointer(uint256[] memory x, uint256[] memory y) external twice returns (uint256 r) {
        r = r * 10 + x[0];
        assembly {
            x := y
        }
    }
}

contract RepeatedConstructor {
    uint256 public total;
    uint256[] public kept;
    modifier again() {
        _;
        _;
    }
    constructor(uint256 n, uint256[] memory x, uint256[2] memory f) again {
        total += n;
        n = 100;
        kept.push(x[0]);
        x = new uint256[](1);
        kept.push(f[0]);
        f = [uint256(1), 2];
    }
}

contract RepeatedConstructorWrites {
    uint256[] public kept;
    modifier again() {
        _;
        _;
    }
    constructor(uint256[] memory x) again {
        kept.push(x[0]);
        x[0] = 9;
        x = new uint256[](1);
    }
}

contract RepeatedBase {
    uint256[] public kept;
    modifier again() {
        _;
        _;
    }
    constructor(uint256[] memory x) again {
        kept.push(x[0]);
        x = new uint256[](1);
    }
}

contract RepeatedDerived is RepeatedBase {
    constructor(uint256[] memory y) RepeatedBase(y) {
        kept.push(y[0]);
    }
}
