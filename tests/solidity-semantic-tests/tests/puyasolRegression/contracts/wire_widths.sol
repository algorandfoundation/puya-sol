// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// A return value and an event field share one width rule.
contract WireWidths {
    struct S { int8 a; uint24 b; bool c; }
    event E(int8 a, uint24 b, uint64 u, int8[] c, S s, int256 big, uint128 m);

    function f(int8 a, uint24 b, uint64 u, int8[] calldata c, S calldata s, int256 big, uint128 m)
        external returns (int8, uint24, uint64, int8[] memory, S memory, int256, uint128)
    {
        emit E(a, b, u, c, s, big, m);
        return (a, b, u, c, s, big, m);
    }
}
