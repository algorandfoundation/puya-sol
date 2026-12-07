// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

/// A local that copies a parameter, keys a storage access, then is reassigned:
/// the access after the reassignment is another word. Every function reads or
/// writes through `k` twice around `k = b`, for a mapping and for an array.
contract CacheAlias {
    mapping(uint256 => uint256) m;
    uint256[] arr;

    function seed(uint256 a, uint256 b) external {
        m[a] = 11;
        m[b] = 22;
        while (arr.length < 4) arr.push(0);
        arr[a] = 11;
        arr[b] = 22;
    }

    function element(uint256 i) external view returns (uint256) {
        return arr[i];
    }

    /// read, reassign, read: m[a], m[b]
    function readRead(uint256 a, uint256 b) external view returns (uint256 x, uint256 y) {
        uint256 k = a;
        x = m[k];
        k = b;
        y = m[k];
    }

    /// write, reassign, read: m[b]
    function writeRead(uint256 a, uint256 b, uint256 v) external returns (uint256) {
        uint256 k = a;
        m[k] = v;
        k = b;
        return m[k];
    }

    /// t copies k before k changes: m[a], m[b], m[a]
    function chain(uint256 a, uint256 b) external view returns (uint256 x, uint256 y, uint256 z) {
        uint256 k = a;
        uint256 t = k;
        x = m[t];
        k = b;
        y = m[k];
        z = m[t];
    }

    /// reassigned in a branch: (m[a], m[b]) when c, else (m[a], m[a])
    function branch(uint256 a, uint256 b, bool c) external view returns (uint256 x, uint256 y) {
        uint256 k = a;
        x = m[k];
        if (c) k = b;
        y = m[k];
    }

    /// reassigned at the end of each iteration: m[a] + m[b]
    function loop(uint256 a, uint256 b) external view returns (uint256 s) {
        uint256 k = a;
        for (uint256 i = 0; i < 2; i++) {
            s += m[k];
            k = b;
        }
    }

    /// reassigned in assembly: m[a], m[b]
    function asmReassign(uint256 a, uint256 b) external view returns (uint256 x, uint256 y) {
        uint256 k = a;
        x = m[k];
        assembly { k := b }
        y = m[k];
    }

    /// array read, reassign, read: arr[a], arr[b]
    function arrReadRead(uint256 a, uint256 b) external view returns (uint256 x, uint256 y) {
        uint256 k = a;
        x = arr[k];
        k = b;
        y = arr[k];
    }

    /// array write, reassign, read: arr[b]
    function arrWriteRead(uint256 a, uint256 b, uint256 v) external returns (uint256) {
        uint256 k = a;
        arr[k] = v;
        k = b;
        return arr[k];
    }

    /// array write, reassign, write: both elements written
    function arrWriteWrite(uint256 a, uint256 b, uint256 v, uint256 w) external {
        uint256 k = a;
        arr[k] = v;
        k = b;
        arr[k] = w;
    }

    /// array read, reassign, write: arr[a] is returned, arr[b] written
    function arrReadWrite(uint256 a, uint256 b, uint256 w) external returns (uint256) {
        uint256 k = a;
        uint256 x = arr[k];
        k = b;
        arr[k] = w;
        return x;
    }
}
