// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

/// The storage format: hashed words in 64-word page boxes holding only their stored range; declared pages kept.
contract StoragePages {
    struct S { uint256 a; uint256 b; uint256 c; uint256 d; }
    mapping(uint256 => S) internal m;     // slot 0
    uint256[] internal arr;               // slot 1
    string internal s;                    // slot 2
    mapping(uint256 => uint256) internal w; // slot 3

    function setA(uint256 k, uint256 v) external { m[k].a = v; }
    function setB(uint256 k, uint256 v) external { m[k].b = v; }
    function setD(uint256 k, uint256 v) external { m[k].d = v; }
    function setAll(uint256 k, uint256 a, uint256 b, uint256 c, uint256 d) external { m[k] = S(a, b, c, d); }
    function get(uint256 k) external view returns (uint256, uint256, uint256, uint256) {
        S storage e = m[k];
        return (e.a, e.b, e.c, e.d);
    }
    function clear(uint256 k) external { delete m[k]; }

    function pushN(uint256 n) external { for (uint256 i; i < n; i++) arr.push(i + 1); }
    function popN(uint256 n) external { for (uint256 i; i < n; i++) arr.pop(); }
    function sum() external view returns (uint256 t, uint256 n) {
        n = arr.length;
        for (uint256 i; i < n; i++) t += arr[i];
    }

    function setS(string calldata v) external { s = v; }
    function getS() external view returns (string memory) { return s; }
    function clearS() external { delete s; }

    function setW(uint256 k, uint256 v) external { w[k] = v; }
    function getW(uint256 k) external view returns (uint256) { return w[k]; }

    function rawWrite(uint256 slot, uint256 v) external { assembly { sstore(slot, v) } }
    function rawRead(uint256 slot) external view returns (uint256 v) { assembly { v := sload(slot) } }
}
