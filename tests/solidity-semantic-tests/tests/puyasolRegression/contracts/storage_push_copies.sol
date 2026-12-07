// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// `push(x)` of a value that does not fit one AVM value (4,096 bytes): it is copied into the new element in place,
// as an assignment copies it. Each function answers 1,000,000 * the array's length + what it reads back.

// A storage array whose elements convert on the way: 300 words of uint128 are 4,800 bytes.
contract PushConverting {
    uint128[300][] internal rows;
    uint64[300] internal source;

    function push() external returns (uint256) {
        source[0] = 7;
        source[299] = 9;
        rows.push(source);
        return uint256(rows[rows.length - 1][0]) * 1000 + rows[rows.length - 1][299] + rows.length * 1000000;
    }
}

// The same elements, no conversion.
contract PushSame {
    uint128[300][] internal rows;
    uint128[300] internal source;

    function push() external returns (uint256) {
        source[0] = 7;
        source[299] = 9;
        rows.push(source);
        return uint256(rows[rows.length - 1][0]) * 1000 + rows[rows.length - 1][299] + rows.length * 1000000;
    }
}

// A call's result in memory.
contract PushMemoryCall {
    uint256[][] internal rows;

    function make(uint256 n) internal pure returns (uint256[] memory a) {
        a = new uint256[](n);
        a[0] = 7;
        a[n - 1] = 9;
    }

    function push(uint256 n) external returns (uint256) {
        rows.push(make(n));
        return rows[rows.length - 1][0] * 1000 + rows[rows.length - 1][n - 1] + rows.length * 1000000;
    }
}

// One of two objects in memory.
contract PushMemoryConditional {
    uint256[][] internal rows;

    function push(uint256 n, bool first) external returns (uint256) {
        uint256[] memory a = new uint256[](n);
        a[0] = 7;
        a[n - 1] = 9;
        uint256[] memory b = new uint256[](n);
        b[0] = 3;
        b[n - 1] = 4;
        rows.push(first ? a : b);
        return rows[rows.length - 1][0] * 1000 + rows[rows.length - 1][n - 1] + rows.length * 1000000;
    }
}

// An object made where it is pushed.
contract PushMemoryNew {
    uint256[][] internal rows;

    function push(uint256 n) external returns (uint256) {
        rows.push(new uint256[](n));
        return rows[rows.length - 1].length + rows.length * 1000000;
    }
}

// A struct that holds a dynamic array.
contract PushStruct {
    struct S {
        uint256 a;
        uint256[] list;
    }

    S[] internal rows;

    function push(uint256 n) external returns (uint256) {
        uint256[] memory l = new uint256[](n);
        l[n - 1] = 9;
        rows.push(S(5, l));
        return rows[rows.length - 1].a * 1000 + rows[rows.length - 1].list[n - 1] + rows.length * 1000000;
    }
}
