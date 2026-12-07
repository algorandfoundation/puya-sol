// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// Yul reads an internal function pointer as a word and assigns one from a
// word: a pointer stashed in storage and restored, a swap through a Yul
// function, and a forged word that names no function (Panic(0x51) at the call).
contract YulFunctionPointerAssign {
    uint256 stash;

    function double(uint256 x) internal pure returns (uint256) { return 2 * x; }
    function square(uint256 x) internal pure returns (uint256) { return x * x; }

    function save(function (uint256) internal pure returns (uint256) f) internal {
        assembly { sstore(stash.slot, and(0xffff, f)) }
    }

    function load() internal view returns (function (uint256) internal pure returns (uint256) f) {
        assembly { f := and(0xffff, sload(stash.slot)) }
    }

    function roundTrip(bool useSquare, uint256 x) external returns (uint256) {
        save(useSquare ? square : double);
        return load()(x);
    }

    function swapped(bool flip) external pure returns (uint256) {
        function (uint256) internal pure returns (uint256) a = double;
        function (uint256) internal pure returns (uint256) b = square;
        assembly {
            function swap(x, y) -> p, q { p := y q := x }
            if flip { a, b := swap(a, b) }
        }
        return a(5) + 100 * b(3);
    }

    function forged(uint256 word) external pure returns (uint256) {
        function (uint256) internal pure returns (uint256) f;
        assembly { f := word }
        return f(3);
    }
}
