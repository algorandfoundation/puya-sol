// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

contract MemoryReferencePaths {
    struct S { string text; bytes data; }
    uint public calls;

    function conditionalCast(bool pick) external pure returns (string memory, string memory) {
        string memory a = "abc";
        string memory b = "xyz";
        (pick ? bytes(a) : bytes(b))[0] = 0x51;
        return (a, b);
    }

    function castConditional(bool pick) external pure returns (string memory, string memory) {
        string memory a = "abc";
        string memory b = "xyz";
        bytes(pick ? a : b)[1] = 0x51;
        return (a, b);
    }

    function nestedCast(bool pick) external pure returns (string memory, bytes memory) {
        S memory a = S("abc", hex"010203");
        (pick ? bytes(a.text) : a.data)[1] = 0x51;
        return (a.text, a.data);
    }

    function nestedAlias(bool pick) external pure returns (uint, uint, uint) {
        uint[][] memory a = new uint[][](2);
        a[0] = new uint[](1);
        a[1] = new uint[](1);
        uint[] memory b = pick ? a[0] : a[1];
        uint[] memory old = b;
        b[0] = 7;
        b = new uint[](1);
        b[0] = 9;
        return (a[0][0], a[1][0], old[0]);
    }

    function first(bytes memory a, bytes memory) internal pure returns (bytes memory) { return a; }
    function second(bytes memory, bytes memory b) internal pure returns (bytes memory) { return b; }
    function indirect(bool pick) external pure returns (bytes memory, bytes memory) {
        bytes memory a = hex"010203";
        bytes memory b = hex"040506";
        function(bytes memory, bytes memory) internal pure returns (bytes memory) f = pick ? first : second;
        f(a, b)[0] = 0x51;
        return (a, b);
    }

    function chosen(bytes memory a) internal returns (bytes memory) { calls++; return a; }
    function selectedOnce(bool pick) external returns (uint, bytes memory, bytes memory) {
        calls = 0;
        bytes memory a = hex"0102";
        bytes memory b = hex"0304";
        (pick ? chosen(a) : chosen(b))[0] = 0x51;
        return (calls, a, b);
    }
}
