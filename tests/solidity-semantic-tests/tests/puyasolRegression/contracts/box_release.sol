// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

// Zero writes give storage back: a cleared mapping value, a deleted struct and popped array
// words shrink or delete their boxes.
contract BoxRelease {
    struct S { uint256 a; uint256 b; uint256 c; uint256 d; }
    mapping(uint256 => uint256) internal w;
    mapping(uint256 => S) internal m;
    uint256[] internal arr;
    bytes internal bs;

    function setW(uint256 k, uint256 v) external { w[k] = v; }
    function getW(uint256 k) external view returns (uint256) { return w[k]; }
    function setAll(uint256 k) external { m[k] = S(1, 2, 3, 4); }
    function clearA(uint256 k) external { m[k].a = 0; }
    function clearB(uint256 k) external { m[k].b = 0; }
    function clearC(uint256 k) external { m[k].c = 0; }
    function clearD(uint256 k) external { m[k].d = 0; }
    function clearAll(uint256 k) external { delete m[k]; }
    function sum(uint256 k) external view returns (uint256) { S storage s = m[k]; return s.a + s.b + s.c + s.d; }
    function push(uint256 v) external { arr.push(v); }
    function pop() external { arr.pop(); }
    function at(uint256 i) external view returns (uint256) { return arr[i]; }
    function len() external view returns (uint256) { return arr.length; }
    function setBytes(uint256 n) external { bs = new bytes(n); for (uint256 i = 0; i < n; i++) bs[i] = 0x41; }
    function clearBytes() external { delete bs; }
    function bytesLen() external view returns (uint256) { return bs.length; }
}
