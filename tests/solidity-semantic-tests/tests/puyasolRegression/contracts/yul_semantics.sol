// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

// A constant-range memory read grows msize like any other access.
contract YulMsize {
    function grow() external pure returns (uint r) {
        assembly {
            mstore(0, keccak256(0x300, 0x20))
            r := msize()
        }
    }
}

// A constant calldataload offset near 2^64 reads zero.
contract YulCalldataFar {
    function far() external pure returns (uint r) {
        assembly { r := calldataload(0xffffffffffffffe0) }
    }
}

// A Yul function halting with a uint64-typed size and a word offset.
contract YulHaltRegion {
    function fin() external pure returns (uint) {
        assembly {
            function done() {
                mstore(0, 42)
                return(0, add(calldatasize(), 28))
            }
            done()
        }
    }
    function fin2() external pure returns (uint) {
        assembly {
            function done() {
                mstore(0x20, 43)
                return(0x20, msize())
            }
            done()
        }
    }
}

// Whole-byte constant shifts, constant signextend and comparison words.
contract YulWordOps {
    function shifts(uint x) external pure returns (uint l, uint r, uint l8, uint r248) {
        assembly {
            l := shl(224, x)
            r := shr(96, x)
            l8 := shl(8, x)
            r248 := shr(248, x)
        }
    }
    function sext(uint x) external pure returns (uint a, uint b, uint c) {
        assembly {
            a := signextend(0, x)
            b := signextend(1, x)
            c := signextend(30, x)
        }
    }
    function cmp(uint x, uint y) external pure returns (uint r) {
        assembly { r := add(mul(lt(x, y), 10), iszero(eq(x, y))) }
    }
}
