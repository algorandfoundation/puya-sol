// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// Library functions named max, min and name, the names of the members of type(T), taken as function values: assigned
// to a pointer, chosen by a conditional, and called directly.
library Math {
    function max(uint256 a, uint256 b) internal pure returns (uint256) { return a > b ? a : b; }
    function min(uint256 a, uint256 b) internal pure returns (uint256) { return a < b ? a : b; }
    function name() internal pure returns (string memory) { return "x"; }
}
contract LibraryFunctionsNamedLikeMetaMembers {
    function f(uint256 a, uint256 b) external pure returns (uint256) {
        function(uint256, uint256) internal pure returns (uint256) g = Math.max;
        return g(a, b);
    }
    function f2(uint256 a, uint256 b, bool c) external pure returns (uint256) { return (c ? Math.max : Math.min)(a, b); }
    function h() external pure returns (string memory) { function() internal pure returns (string memory) g = Math.name; return g(); }
    function direct(uint256 a, uint256 b) external pure returns (uint256, uint256) { return (Math.max(a, b), Math.min(a, b)); }
}
