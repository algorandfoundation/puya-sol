// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// LargeMemoryObjects: memory objects that can outgrow one 4 KB AVM value live in the
// scratch arena. Measured on solc 0.8.34 + py-evm (legacy and via-IR agree).
contract LargeMemoryObjects {
    struct S { uint256[50] big; uint256 tag; }
    struct Pair { uint256[] a; uint256[] b; }
    uint256 constant N = 3;

    // Literal count of reference elements: 3 x 1632 bytes.
    function many() external pure returns (uint256) {
        S[] memory xs = new S[](3);
        xs[2].tag = 7;
        xs[1].big[49] = 5;
        return xs[2].tag * 10 + xs[1].big[49] + xs.length * 100;
    }

    function manyConst() external pure returns (uint256) {
        S[] memory xs = new S[](N);
        xs[0].big[0] = 2;
        return xs[0].big[0] + xs.length;
    }

    // Children assigned after the outer allocation.
    function grow2d() external pure returns (uint256) {
        uint256[][] memory g = new uint256[][](2);
        g[0] = new uint256[](100);
        g[1] = new uint256[](100);
        g[1][99] = 3;
        return g[1][99] + g[0].length + g[1].length;
    }

    function growLoop(uint256 k) external pure returns (uint256) {
        uint256[][] memory g = new uint256[][](k);
        for (uint256 i = 0; i < k; i++) g[i] = new uint256[](60);
        g[k - 1][59] = 8;
        uint256 s;
        for (uint256 i = 0; i < k; i++) s += g[i].length;
        return s + g[k - 1][59];
    }

    function growStruct() external pure returns (uint256) {
        Pair memory p;
        p.a = new uint256[](90);
        p.b = new uint256[](90);
        p.b[89] = 4;
        return p.b[89] + p.a.length;
    }

    function growStrings() external pure returns (uint256) {
        string[] memory names = new string[](3);
        names[0] = string(new bytes(2000));
        names[1] = string(new bytes(2100));
        names[2] = "abc";
        return bytes(names[0]).length + bytes(names[1]).length + bytes(names[2]).length;
    }

    function growViaCall() external pure returns (uint256) {
        uint256[][] memory g = new uint256[][](2);
        fill(g);
        return g[0].length + g[1].length + g[1][99];
    }

    function fill(uint256[][] memory g) internal pure {
        g[0] = new uint256[](100);
        g[1] = new uint256[](100);
        g[1][99] = 6;
    }

    // Controls that fit in one value.
    function fits() external pure returns (uint256) {
        uint256[][] memory g = new uint256[][](2);
        g[0] = new uint256[](10);
        g[1] = new uint256[](10);
        g[1][9] = 3;
        return g[1][9] + g[0].length;
    }

    function fitsNames() external pure returns (uint256) {
        string[] memory names = new string[](2);
        names[0] = "ab";
        names[1] = "cde";
        return bytes(names[0]).length * 10 + bytes(names[1]).length;
    }
}
