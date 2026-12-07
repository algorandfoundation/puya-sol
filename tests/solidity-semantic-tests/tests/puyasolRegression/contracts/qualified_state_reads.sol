// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

contract QualifiedBase {
    struct S { uint a; uint b; }
    S baseS;
    uint[2] fixedArr;
    mapping(uint => uint) m;
}

contract QualifiedStateReads is QualifiedBase {
    struct T { uint[] xs; uint y; }
    S s;
    uint[] arr;
    bytes data;
    T t;

    function set() public {
        s.a = 1; s.b = 2;
        baseS.a = 10; baseS.b = 20;
        arr.push(7);
        fixedArr[0] = 3; fixedArr[1] = 4;
        m[3] = 9;
        data = hex"abcd";
        t.xs.push(5); t.xs.push(6); t.y = 8;
    }
    function structCopy() public view returns (uint, uint) {
        S memory x = QualifiedStateReads.s;
        return (x.a, x.b);
    }
    function baseStructCopy() public view returns (uint, uint) {
        S memory x = QualifiedBase.baseS;
        return (x.a, x.b);
    }
    function dynamicArray() public view returns (uint[] memory) {
        return QualifiedStateReads.arr;
    }
    function fixedArray() public view returns (uint[2] memory) {
        return QualifiedBase.fixedArr;
    }
    function nestedStruct() public view returns (uint[] memory, uint) {
        T memory x = QualifiedStateReads.t;
        return (x.xs, x.y);
    }
    function byteString() public view returns (bytes memory) {
        return QualifiedStateReads.data;
    }
    function mappingPointer(uint k) public view returns (uint) {
        mapping(uint => uint) storage p = QualifiedBase.m;
        return p[k];
    }
    function arrayLength() public view returns (uint) {
        return QualifiedStateReads.arr.length;
    }
}
