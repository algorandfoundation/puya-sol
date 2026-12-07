// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// `add(p, k)` as a memory offset: the narrow-pointer fast path (uint64(p) + k) and the exact
// 256-bit path (wide p, the mod-2^256 wrap) must address the same EVM memory word.
contract PointerOffset {
    // write through add(p, 0x40), read back through a plain variable offset
    function narrow(uint256 p, uint256 v) external pure returns (uint256 r) {
        assembly {
            mstore(add(p, 0x40), v)
            let q := add(p, 0x40)
            r := mload(q)
        }
    }

    // commuted operands: add(k, p)
    function commuted(uint256 p, uint256 v) external pure returns (uint256 r) {
        assembly {
            mstore(add(0x20, p), v)
            r := mload(add(p, 0x20))
        }
    }

    // p = 2^256 - 0x20: add(p, 0x40) wraps to 0x20, a valid EVM offset
    function wraps(uint256 v) external pure returns (uint256 r) {
        assembly {
            let p := sub(0, 0x20)
            mstore(add(p, 0x40), v)
            r := mload(0x20)
        }
    }

    // p fits 64 bits but p + k does not: no valid memory offset on either machine
    function overflows(uint256 p) external pure returns (uint256 r) {
        assembly {
            r := mload(add(p, 0x40))
        }
    }
}
