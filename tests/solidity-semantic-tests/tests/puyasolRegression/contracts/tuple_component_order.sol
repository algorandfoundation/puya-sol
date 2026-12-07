// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

/// Expectations: legacy and via-IR solc 0.8.34 agree on every function.
contract TupleOrder {
    struct S { uint256 a; uint256 b; }
    uint256 x = 1;
    uint256 bal = 100;
    uint256 cnt = 5;
    uint256[] trace;
    string str = "old";
    mapping(uint256 => uint256) m;
    S s;
    uint256[] arr;

    function readCnt() internal view returns (uint256) { return cnt; }
    function mark(uint256 v) internal returns (uint256) { trace.push(v); return v; }

    function tup() external returns (uint256, uint256) { x = 1; return (x, x++); }
    function tupBal(uint256 amt) external returns (uint256, uint256) { bal = 100; return (bal, bal -= amt); }
    function declTuple() external returns (uint256, uint256) { x = 1; (uint256 p, uint256 q) = (x, x++); return (p, q); }
    function assignTuple() external returns (uint256 a, uint256 b) { cnt = 5; (a, b) = (readCnt(), cnt += 10); }
    function assignValue() external returns (uint256, uint256) { x = 1; return (x, x = 7); }
    function threeWay() external returns (uint256, uint256, uint256) { x = 1; return (x++, x, x++); }
    function nestedAssign() external returns (uint256 a, uint256 b, uint256 c) { x = 1; (a, (b, c)) = (x, (x++, x)); }
    function localTuple() external pure returns (uint256, uint256) { uint256 y = 1; return (y, y++); }
    function memoryTuple() external pure returns (uint256, uint256) {
        uint256[] memory v = new uint256[](1);
        v[0] = 1;
        return (v[0], v[0]++);
    }
    function mappingTuple() external returns (uint256, uint256) { m[1] = 1; return (m[1], m[1]++); }
    function structField() external returns (uint256, uint256) { s.a = 1; return (s.a, s.a++); }
    function viewAfterWrite() external returns (uint256, uint256) { cnt = 5; return (readCnt(), cnt += 10); }
    function laterPure() external returns (uint256, uint256) { x = 1; return (x++, x); }
    function marks() external returns (uint256[] memory) {
        delete trace;
        (uint256 a, uint256 b, uint256 c) = (mark(1), mark(2), mark(3));
        return a + b + c == 6 ? trace : new uint256[](0);
    }
    function statementTuple() external returns (uint256[] memory) { delete trace; (mark(1), mark(2)); return trace; }

    function memoryElement() external pure returns (uint256[] memory, uint256) {
        uint256[] memory v = new uint256[](1);
        return (v, v[0] = 5);
    }
    function memoryRebind() external pure returns (uint256[] memory, uint256[] memory) {
        uint256[] memory v = new uint256[](1);
        uint256[] memory w = new uint256[](2);
        return (v, v = w);
    }
    function storageString() external returns (string memory, string memory) { str = "old"; return (str, str = "new"); }
    function storageArray() external returns (uint256[] memory, uint256) {
        delete arr;
        arr.push(1);
        return (arr, arr[0] = 9);
    }
    function structCopy() external returns (uint256, uint256) {
        s.a = 1;
        S memory copy = s;
        return (copy.a, s.a = 4);
    }
}
