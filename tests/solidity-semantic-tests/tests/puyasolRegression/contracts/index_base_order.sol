// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

/// solc reads the base of an index access before the index expression runs: an index that re-points the
/// base's variable still indexes the old object.
contract IndexBaseOrder {
    struct Holder { uint256[] arr; uint256 n; }

    function rebind(uint256[] memory v, uint256[] memory w) external pure returns (uint256) {
        return v[(v = w).length - 1];
    }

    function field(Holder memory h, Holder memory g) external pure returns (uint256) { return h.arr[(h = g).n]; }

    function fieldRepoint(Holder memory h, Holder memory g) external pure returns (uint256) {
        return h.arr[(h.arr = g.arr).length - 1];
    }

    function nested(uint256[][] memory m, uint256[][] memory k) external pure returns (uint256) {
        return m[0][(m = k)[0].length - 1];
    }

    function byteArray(bytes memory b, bytes memory c) external pure returns (bytes1) { return b[(b = c).length - 1]; }

    function fixedArray(uint256[3] memory v, uint256[3] memory w) external pure returns (uint256) { return v[(v = w)[0]]; }

    function writeOld(uint256[] memory v, uint256[] memory w) external pure returns (uint256, uint256, uint256) {
        uint256[] memory old = v;
        v[(v = w).length - 1] = 77;
        return (old[old.length - 1], v[v.length - 1], w[w.length - 1]);
    }

    function elementWrite(uint256[] memory v) external pure returns (uint256) { return v[v[2] = 2]; }

    function sum(uint256[] memory v, uint256[] memory w) external pure returns (uint256) { return v[0] + (v = w)[0]; }
}
