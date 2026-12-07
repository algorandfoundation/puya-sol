// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

/// `calldataload` at a constant offset, in the assembly block itself and inside a Yul function of it: inside
/// the parameters' head, across its end and past it.
contract YulFunctionCalldataLoad {
    function inBlock(uint256 a, uint256 b) external pure returns (uint256 r) {
        assembly { r := add(calldataload(4), mul(calldataload(36), 3)) }
    }
    function inFunction(uint256 a, uint256 b) external pure returns (uint256 r) {
        assembly {
            function first() -> v { v := calldataload(4) }
            function second() -> v { v := calldataload(36) }
            r := add(first(), mul(second(), 3))
        }
    }
    function nested(uint256 a, uint256 b) external pure returns (uint256 r) {
        assembly {
            function word(at) -> v { v := calldataload(at) }
            function second() -> v { v := add(calldataload(36), word(4)) }
            function both() -> v { v := mul(second(), 2) }
            r := both()
        }
    }
    function firstWord(uint256 a) external pure returns (uint256 r) {
        assembly {
            function head() -> v { v := calldataload(0) }
            r := and(head(), sub(shl(224, 1), 1))
        }
    }
    function acrossEnd(uint256 a) external pure returns (uint256 r) {
        assembly {
            function tail() -> v { v := calldataload(20) }
            r := tail()
        }
    }
    function pastEnd(uint256 a) external pure returns (uint256 r) {
        assembly {
            function beyond() -> v { v := calldataload(36) }
            r := add(beyond(), a)
        }
    }
    function noArguments() external pure returns (uint256 r) {
        assembly {
            function head() -> v { v := calldataload(0) }
            function after4() -> v { v := calldataload(4) }
            r := add(and(head(), 0xff), after4())
        }
    }
    function dynamicHead(uint256 a, bytes calldata data) external pure returns (uint256 r) {
        assembly {
            function offsetWord() -> v { v := calldataload(36) }
            function lengthWord() -> v { v := calldataload(68) }
            r := add(mul(offsetWord(), 1000), lengthWord())
        }
    }
    function shared(uint256 a) public pure returns (uint256 r) {
        assembly {
            function first() -> v { v := calldataload(4) }
            r := first()
        }
    }
    function throughShared(uint256 a, uint256 b) external pure returns (uint256) {
        return shared(b) + a;
    }
}
