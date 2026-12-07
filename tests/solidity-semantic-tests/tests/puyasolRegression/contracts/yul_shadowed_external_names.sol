// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

// A Yul function parameter or return variable that spells a Solidity constant or state variable the same block
// also reads. solc resolves an identifier to the innermost Yul declaration first and only otherwise to the Solidity
// one (AsmAnalyzer), so inside the Yul function the name is the Yul variable. (solc rejects a `let` shadowing an
// outer name, and a Yul variable spelling a Solidity local or parameter.)
contract YulShadowedExternalNames {
    uint256 constant n = 8;
    uint256 stored = 5;

    function constantShadowedByParameter() public pure returns (uint256 param, uint256 constant_) {
        assembly {
            function g(n) -> r { r := n }
            param := g(2)
            constant_ := n
        }
    }

    function constantShadowedByReturnVariable() public pure returns (uint256 ret, uint256 constant_) {
        assembly {
            function g() -> n { n := 3 }
            ret := g()
            constant_ := n
        }
    }

    // The constant is also the argument of the shadowing parameter.
    function constantAsArgumentOfShadowingParameter() public pure returns (uint256 r) {
        assembly {
            function g(n) -> s { s := mul(n, 10) }
            r := add(g(n), g(1))
        }
    }

    // One Yul function reads the constant, another shadows it, a third nests both.
    function constantReadBesideShadowingFunctions() public pure returns (uint256 r) {
        assembly {
            function reads() -> v { v := n }
            function shadows(n) -> v { v := add(n, reads()) }
            function nests(x) -> v {
                function inner(n) -> w { w := mul(n, 2) }
                v := add(inner(x), shadows(x))
            }
            r := add(mul(nests(1), 1000), reads())
        }
    }

    function stateVariableShadowedByParameter() public view returns (uint256 inner, uint256 value, uint256 offset) {
        assembly {
            function g(stored) -> r { r := add(stored, 1) }
            inner := g(10)
            value := sload(stored.slot)
            offset := stored.offset
        }
    }

    function stateVariableShadowedByReturnVariable() public view returns (uint256 ret, uint256 value) {
        assembly {
            function g() -> stored { stored := 7 }
            ret := g()
            value := sload(stored.slot)
        }
    }
}
