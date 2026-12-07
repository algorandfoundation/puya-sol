// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// Assembly reaches fixed slots through the parameters of Yul functions, passed numbers at every call: a literal,
// a Solidity constant, a builtin over a literal, or a caller's own parameter that is one of these.
contract Sha256YulParameterSlots {
    uint256 public a;
    uint256 public b;
    uint256 constant B_SLOT = 1;

    function write(uint256 x, uint256 y) external {
        assembly {
            function w(s, v) { sstore(s, v) }
            function forward(s, v) { w(s, v) }
            w(0, x)
            forward(B_SLOT, y)
        }
    }

    function read() external view returns (uint256 x, uint256 y) {
        assembly {
            function r(s) -> v { v := sload(s) }
            x := r(0)
            y := r(add(0, 1))
        }
    }
}
