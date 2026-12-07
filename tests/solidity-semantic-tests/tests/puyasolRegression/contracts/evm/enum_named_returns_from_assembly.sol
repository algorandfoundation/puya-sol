// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// An enum-typed named return written in assembly is validated when it is returned: one and several results, explicit
// and implicit returns, with and without a modifier.
contract EnumNamedReturnsFromAssembly {
    enum E { A, B, C }
    modifier m() { _; }
    function one() public pure returns (E e) { assembly { e := 5 } }
    function two() public pure returns (E e, uint256 x) { assembly { e := 5 } x = 1; }
    function twoOk() public pure returns (E e, uint256 x) { assembly { e := 2 } x = 1; }
    function twoExplicit() public pure returns (E, uint256) { E e; assembly { e := 5 } return (e, 1); }
    function oneMod() public pure m returns (E e) { assembly { e := 5 } }
    function twoMod() public pure m returns (uint256 x, E e) { assembly { e := 7 } x = 1; }
}
