// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

// Yul functions that end the call with return/stop, lowered as subroutines.
contract YulTerminatingFunctions {
    uint256 public counter;

    // Returns a value on one path, ends the call on the other.
    function pick(bool stopEarly) external pure returns (uint256) {
        assembly {
            function choose(c) -> r {
                if c {
                    mstore(0, 7)
                    return(0, 32)
                }
                r := 5
            }
            let v := choose(stopEarly)
            mstore(0, add(v, 1))
            return(0, 32)
        }
    }

    // A terminating call nested in another function: nothing after it runs.
    function nested(uint256 v) external returns (uint256) {
        assembly {
            function inner(x) {
                mstore(0, x)
                return(0, 32)
            }
            function outer(x) {
                inner(add(x, 1))
                sstore(counter.slot, 999)
            }
            outer(v)
            sstore(counter.slot, 888)
        }
    }

    // Recursion that ends the call at the bottom.
    function recurse(uint256 n) external pure returns (uint256) {
        assembly {
            function down(k) {
                if iszero(k) {
                    mstore(0, 99)
                    return(0, 32)
                }
                down(sub(k, 1))
            }
            down(n)
        }
    }

    // stop(): writes before it persist, writes after it never happen.
    function halt(uint256 v) external {
        assembly {
            function finish(x) {
                sstore(counter.slot, x)
                stop()
            }
            finish(v)
            sstore(counter.slot, 777)
        }
    }

    // `leave` leaves only the function; the caller continues.
    function leaveEarly(bool skip) external pure returns (uint256) {
        assembly {
            function maybe(c) {
                if c { leave }
                mstore(0, 1)
                return(0, 32)
            }
            maybe(skip)
            mstore(0, 2)
            return(0, 32)
        }
    }

    // Two words through the typed return.
    function pair(uint256 a) external pure returns (uint256, uint256) {
        assembly {
            function two(x) {
                mstore(0, x)
                mstore(32, mul(x, 2))
                return(0, 64)
            }
            two(a)
        }
    }

    // Inside a self-call the return ends only the callee.
    function selfCall(uint256 v) external view returns (uint256) {
        return this.nestedView(v) + 1000;
    }

    function nestedView(uint256 v) external pure returns (uint256) {
        assembly {
            function inner(x) {
                mstore(0, mul(x, 3))
                return(0, 32)
            }
            inner(v)
        }
    }
}
