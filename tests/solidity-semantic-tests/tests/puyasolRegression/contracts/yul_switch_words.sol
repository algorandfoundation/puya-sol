// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// A Yul `switch` compares whole words: a scrutinee over 64 bits equals no small case literal, a comparison
// result is 0 or 1, and the scrutinee is evaluated once.
contract YulSwitchWords {
    uint256 count;

    function onWord(uint256 x) external pure returns (uint256 r) {
        assembly { switch x case 0 { r := 10 } case 1 { r := 11 } case 7 { r := 17 } default { r := 99 } }
    }
    function noDefault(uint256 x) external pure returns (uint256 r) {
        assembly { r := 5 switch x case 2 { r := 12 } case 3 { r := 13 } }
    }
    function onBool(uint256 x) external pure returns (uint256 r) {
        assembly { switch iszero(x) case 0 { r := 20 } case 1 { r := 21 } }
    }
    function onCompare(uint256 a, uint256 b) external pure returns (uint256 r) {
        assembly { switch lt(a, b) case 1 { r := 31 } default { r := 30 } }
    }
    function boolAgainstTwo(uint256 x) external pure returns (uint256 r) {
        assembly { switch iszero(x) case 2 { r := 42 } default { r := 40 } }
    }
    function wideCase(uint256 x) external pure returns (uint256 r) {
        assembly { switch x case 0x10000000000000000 { r := 51 } case 5 { r := 55 } default { r := 50 } }
    }
    function maxCase(uint256 x) external pure returns (uint256 r) {
        assembly { switch x case 0xffffffffffffffff { r := 61 } case 0 { r := 60 } default { r := 69 } }
    }
    function onSelector(bytes calldata d) external pure returns (uint256 r) {
        assembly {
            switch shr(224, calldataload(d.offset))
            case 0xa9059cbb { r := 71 } case 0x70a08231 { r := 72 } default { r := 79 }
        }
    }
    function onceOnly() external returns (uint256 r) {
        assembly {
            function bump() -> v { v := add(sload(count.slot), 1) sstore(count.slot, v) }
            switch bump() case 1 { r := 81 } case 2 { r := 82 } default { r := 89 }
            r := add(mul(r, 1000), sload(count.slot))
        }
    }
}
