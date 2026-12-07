// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// A function that can reach a Yul `return` is called through an internal function pointer: the caller writes
// through its memory result and reads through the argument.
contract HaltBehindPointer {
    function halt(bool c) internal pure { if (c) { assembly { return(0, 0) } } }
    function same(uint256[] memory a, bool c) internal pure returns (uint256[] memory) { halt(c); return a; }
    function plain(uint256[] memory a, bool) internal pure returns (uint256[] memory) { return a; }
    function t(uint256 n) external pure returns (uint256) {
        function(uint256[] memory, bool) internal pure returns (uint256[] memory) target = n > 1 ? plain : same;
        uint256[] memory a = new uint256[](n);
        uint256[] memory b = target(a, false);
        b[0] = 7;
        return a[0];
    }
}
