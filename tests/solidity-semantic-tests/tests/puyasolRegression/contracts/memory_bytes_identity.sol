// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

// puyasolRegression — NOT an o.g. semantic test.
// bytes/string are memory references too: a callee's element write and an
// alias's element write must be visible through the original name.
contract MemoryBytesIdentity {
    function same(bytes memory a, bytes memory b) internal pure returns (bool r) {
        assembly { r := eq(a, b) }
    }

    function repeatedPointer() external pure returns (bool) {
        bytes memory b = new bytes(1);
        return same(b, b);
    }

    function distinctPointers() external pure returns (bool) {
        return same(new bytes(1), new bytes(1));
    }

    function aliasedPointer() external pure returns (bool r) {
        bytes memory b = new bytes(1);
        bytes memory c = b;
        assembly { let p := b r := eq(p, c) }
    }

    function setFirst(bytes memory b) internal pure { b[0] = 0x11; }

    function throughCall() external pure returns (uint8) {
        bytes memory b = new bytes(2);
        setFirst(b);
        return uint8(b[0]);
    }

    function throughAlias() external pure returns (uint8, uint8) {
        bytes memory b = new bytes(2);
        bytes memory c = b;
        c[1] = 0x22;
        c = new bytes(1);
        c[0] = 0x33;
        return (uint8(b[1]), uint8(c[0]));
    }

    function stringCast() external pure returns (uint8) {
        string memory s = "ab";
        bytes memory raw = bytes(s);
        raw[0] = 0x7a;
        return uint8(bytes(s)[0]);
    }
}
