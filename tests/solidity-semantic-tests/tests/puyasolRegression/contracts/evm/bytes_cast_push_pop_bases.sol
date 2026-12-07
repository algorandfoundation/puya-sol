// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// push and pop through bytes(...) of a string held in a struct member, a mapping entry, an array element, a storage
// pointer, a parenthesized and a conditional base.
contract BytesCastPushPopBases {
    struct S { uint256 id; string name; bytes data; }
    S s;
    mapping(uint256 => string) m;
    string[] arr;
    string plain;
    bytes pb;
    function structMember() external returns (string memory o, uint256 l) {
        s.name = "ab"; bytes(s.name).push(0x43); bytes(s.name).push() = 0x44; bytes(s.name).pop();
        s.data.push(0x01); s.data.push() = 0x02;
        o = s.name; l = bytes(s.name).length * 10 + s.data.length; delete s;
    }
    function mappingEntry() external returns (string memory o) {
        m[7] = "xy"; bytes(m[7]).push("z"); bytes(m[7]).push(); bytes(m[7]).pop();
        o = m[7]; delete m[7];
    }
    function arrayElem() external returns (string memory o) {
        arr.push("q"); bytes(arr[0]).push("r"); bytes(arr[0]).push("s"); bytes(arr[0]).pop();
        o = arr[0]; arr.pop();
    }
    function ptr() external returns (string memory o, bytes memory o2) {
        plain = "12";
        string storage p = plain; bytes(p).push("3");
        bytes storage q = bytes(plain); q.push("4");
        bytes storage r = pb; r.push(0x09); (r).push(0x0a);
        o = plain; o2 = pb; delete plain; delete pb;
    }
    function paren() external returns (string memory o) {
        plain = "ab"; (bytes(plain)).push("c"); bytes((plain)).push("d"); (bytes(plain)).pop();
        o = plain; delete plain;
    }
    function cond(bool c) external returns (string memory o, bytes memory o2) {
        plain = "p"; pb = hex"01";
        (c ? bytes(plain) : pb).push(0x41);
        o = plain; o2 = pb; delete plain; delete pb;
    }
    function long() external returns (string memory o, uint256 l) {
        s.name = "0123456789012345678901234567890"; // 31
        bytes(s.name).push("a"); bytes(s.name).push("b"); // 33
        l = bytes(s.name).length; bytes(s.name).pop(); bytes(s.name).pop(); bytes(s.name).pop();
        o = s.name; l = l * 100 + bytes(s.name).length; delete s;
    }
}
