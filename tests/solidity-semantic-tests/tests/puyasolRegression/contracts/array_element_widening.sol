// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

/// Copies of a memory or calldata array into storage whose element type is wider: solc converts each element.
contract ArrayElementWidening {
    bytes4[] b4;
    bytes32[] b32;
    uint256[2][] pairs;
    uint256[][] nest;
    bytes8[][] nest8;
    bytes4[][] rows;
    bytes4[300] big;
    mapping(uint256 => bytes4[]) byKey;
    struct S { bytes4[] a; }
    S st;

    function fromMemory(bytes2[] calldata xs) external returns (bytes4[] memory) {
        bytes2[] memory m = xs;
        b4 = m;
        return b4;
    }

    function fromCalldata(bytes2[] calldata xs) external returns (bytes4[] memory) {
        b4 = xs;
        return b4;
    }

    function fromNew() external returns (bytes4[] memory) {
        bytes2[] memory m = new bytes2[](2);
        m[0] = 0xffee;
        m[1] = 0x0102;
        b4 = m;
        return b4;
    }

    function toMember(bytes2[] calldata xs) external returns (bytes4[] memory) {
        bytes2[] memory m = xs;
        st.a = m;
        return st.a;
    }

    function toWord(bytes1[] calldata xs) external returns (bytes32[] memory) {
        bytes1[] memory m = xs;
        b32 = m;
        return b32;
    }

    function toPairs(uint8[2][] calldata xs) external returns (uint256[2][] memory) {
        uint8[2][] memory m = xs;
        pairs = m;
        return pairs;
    }

    function toPairsFromCalldata(uint8[2][] calldata xs) external returns (uint256[2][] memory) {
        pairs = xs;
        return pairs;
    }

    function toNested(uint8[][] calldata xs) external returns (uint256[][] memory) {
        uint8[][] memory m = xs;
        nest = m;
        return nest;
    }

    function toNestedBytes(bytes4[][] calldata xs) external returns (bytes8[][] memory) {
        bytes4[][] memory m = xs;
        nest8 = m;
        return nest8;
    }

    function toLong() external returns (bytes4, bytes4, bytes4) {
        bytes2[300] memory m;
        m[0] = 0xffee;
        m[299] = 0x0102;
        big = m;
        return (big[0], big[1], big[299]);
    }

    function fromStaticOfDynamic() external returns (uint256[][] memory) {
        uint8[][2] memory m;
        m[0] = new uint8[](1);
        m[1] = new uint8[](3);
        m[1][2] = 9;
        nest = m;
        return nest;
    }

    function fromStaticOfStatic() external returns (uint256[][] memory) {
        uint8[2][2] memory m = [[1, 2], [3, 4]];
        nest = m;
        return nest;
    }

    function rowsFromStatic() external returns (bytes4[][] memory) {
        bytes2[][2] memory m;
        m[0] = new bytes2[](1);
        m[0][0] = 0xaabb;
        rows = m;
        return rows;
    }

    function pushRow(bytes2[] calldata xs) external returns (bytes4[][] memory) {
        bytes2[] memory m = xs;
        rows.push(m);
        return rows;
    }

    function setLastRow(bytes2[] calldata xs) external returns (bytes4[][] memory) {
        rows.push();
        rows[rows.length - 1] = xs;
        return rows;
    }

    function setKey(bytes2[] calldata xs) external returns (bytes4[] memory) {
        byKey[3] = xs;
        return byKey[3];
    }
}
