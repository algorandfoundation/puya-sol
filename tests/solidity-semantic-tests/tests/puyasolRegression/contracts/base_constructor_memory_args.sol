// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// memory arguments to base constructors are passed by reference, like
// any internal call. Measured on solc 0.8.34 + py-evm (legacy and via-IR).

function freshArray() pure returns (uint256[] memory a) {
    a = new uint256[](2);
    a[0] = 9;
    a[1] = 7;
}

struct P {
    uint256 x;
    uint256 y;
}

abstract contract Mutator {
    uint256 public baseSaw;

    constructor(uint256[] memory a) {
        baseSaw = a[0];
        a[0] = 42;
    }
}

// Modifier-style base call in the constructor header.
abstract contract Header is Mutator {
    uint256 public derivedSaw;

    constructor(uint256[] memory x) Mutator(x) {
        derivedSaw = x[0];
    }
}

contract HeaderTop is Header(freshArray()) {}

// Inheritance-specifier base call.
abstract contract Spec is Mutator(freshArray()) {}

abstract contract SpecMid is Spec {
    constructor(uint256[] memory x) {
        x[1] = 5;
    }
}

contract SpecTop is SpecMid(freshArray()) {}

// Two parameters sharing one array.
abstract contract Pair {
    uint256 public pairSaw;

    constructor(uint256[] memory a, uint256[] memory b) {
        a[0] = 11;
        pairSaw = b[0];
    }
}

abstract contract PairMid is Pair {
    uint256 public pairAfter;

    constructor(uint256[] memory x) Pair(x, x) {
        pairAfter = x[0] + x[1];
    }
}

contract PairTop is PairMid(freshArray()) {}

// Struct argument, two levels deep.
abstract contract SBase {
    constructor(P memory p) {
        p.x += 100;
    }
}

abstract contract SMid is SBase {
    constructor(P memory p) SBase(p) {
        p.y += p.x;
    }
}

abstract contract SLeaf is SMid {
    uint256 public sx;
    uint256 public sy;

    constructor(P memory p) SMid(p) {
        sx = p.x;
        sy = p.y;
    }
}

contract STop is SLeaf(P(1, 2)) {}
