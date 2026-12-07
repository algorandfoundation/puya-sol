// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

// puyasolRegression — NOT an o.g. semantic test.
// Sharing rules: a mutating callee reached through a function pointer, delete
// through an alias, a copy nobody mutates, a struct-constructor alias, and a
// bytes callee reached through a function pointer.
contract MemorySharingRules {
    struct S { uint256[] items; }

    function bump(uint256[] memory a) internal pure { a[0] += 1; }
    function setFirst(bytes memory b) internal pure { b[0] = 0x11; }

    function throughPointer() external pure returns (uint256) {
        uint256[] memory a = new uint256[](1);
        function(uint256[] memory) internal pure f = bump;
        f(a);
        f(a);
        return a[0];
    }

    function deleteThroughAlias() external pure returns (uint256, uint256, uint256) {
        uint256[] memory a = new uint256[](2);
        a[0] = 5;
        a[1] = 6;
        uint256[] memory b = a;
        delete a;
        return (b[0], b.length, a.length);
    }

    function cleanCopyReads() external pure returns (uint256, uint256) {
        uint256[] memory a = new uint256[](1);
        a[0] = 3;
        uint256[] memory b = a;
        a = new uint256[](1);
        return (b[0], a[0]);
    }

    function structCtorAlias() external pure returns (uint256) {
        uint256[] memory a = new uint256[](1);
        S memory s = S(a);
        s.items[0] = 9;
        return a[0];
    }

    function bytesThroughPointer() external pure returns (uint8) {
        bytes memory b = new bytes(1);
        function(bytes memory) internal pure g = setFirst;
        g(b);
        return uint8(b[0]);
    }
}
