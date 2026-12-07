// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

// A Yul function that ends the call (`return`) is inlined; its parameters are
// still 256-bit words that the body may reassign.
contract YulInlineParamWord {
    function boolArgument(uint256 a, uint256 b) external pure returns (uint256) {
        assembly {
            function bump(x) {
                x := add(x, 1)
                mstore(0, x)
                return(0, 32)
            }
            bump(lt(a, b))
        }
    }

    function narrowArgument(uint64 n) external pure returns (uint256) {
        assembly {
            function flip(x) {
                x := not(x)
                mstore(0, x)
                return(0, 32)
            }
            flip(n)
        }
    }

    function shiftedArgument(uint64 n) external pure returns (uint256) {
        assembly {
            function widen(x) {
                x := shl(128, x)
                mstore(0, x)
                return(0, 32)
            }
            widen(n)
        }
    }

    function builtinArgument() external pure returns (uint256) {
        assembly {
            function flip(x) {
                x := not(x)
                mstore(0, x)
                return(0, 32)
            }
            flip(returndatasize())
        }
    }

    function memoryArgument(uint256 v) external pure returns (uint256) {
        uint256[] memory values = new uint256[](2);
        values[1] = v;
        assembly {
            function second(p) {
                p := add(p, 64)
                mstore(0, add(mload(p), 1))
                return(0, 32)
            }
            second(values)
        }
    }
}
