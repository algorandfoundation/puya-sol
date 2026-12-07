// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

contract MemoryLargeConsumers {
    function concatenate(uint n, uint m) external pure returns (uint size, bytes1 original, bytes1 left, bytes1 right, bytes1 last) {
        bytes memory a = new bytes(n);
        bytes memory b = new bytes(m);
        a[0] = 0x11; a[n - 1] = 0x22;
        b[0] = 0x33; b[m - 1] = 0x44;
        bytes memory c = bytes.concat(a, b);
        c[0] = 0x55;
        size = c.length;
        original = a[0];
        left = c[n - 1];
        right = c[n];
        last = c[size - 1];
    }

    function strings(uint n) external pure returns (uint, bytes1, bytes1) {
        bytes memory a = new bytes(n); a[n - 1] = 0x61;
        string memory c = string.concat(string(a), "bc");
        return (bytes(c).length, bytes(c)[n - 1], bytes(c)[n + 1]);
    }

    function fixedParts(uint n) external pure returns (uint, bytes1, bytes1, bytes1) {
        bytes memory a = new bytes(n); a[n - 1] = 0x61;
        bytes memory b = bytes.concat(bytes2(0x1234), a, hex"beef");
        return (b.length, b[0], b[n + 1], b[n + 3]);
    }

    function selectedLength(uint n, bool pick) external pure returns (uint, uint) {
        bytes memory a = new bytes(n);
        bytes memory b = new bytes(2);
        return ((pick ? a : b).length, bytes(string(a)).length);
    }

    function change(bytes memory a) internal pure returns (bytes memory) {
        a[0] = 0x71;
        return hex"72";
    }
    function evaluation() external pure returns (bytes memory) {
        bytes memory a = hex"6162";
        return bytes.concat(a, change(a));
    }

    function discarded(uint n) external pure returns (uint) {
        bytes memory a = new bytes(n);
        bytes.concat(a, a);
        return 42;
    }

    function returned(uint n) internal pure returns (bytes memory) {
        return bytes.concat(new bytes(n), hex"71");
    }

    function returnedLength(uint n) external pure returns (uint, bytes1) {
        bytes memory a = returned(n);
        return (a.length, a[n]);
    }
}
