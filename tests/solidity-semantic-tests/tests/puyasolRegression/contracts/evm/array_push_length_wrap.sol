// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// `push` on storage arrays whose length word holds 2^256 - 1, set by assembly. Each array is followed by a variable
// whose word a 33-byte length would reach.
contract ArrayPushLengthWrap {
    uint256[] arr;
    uint256 after1 = 0x1111111111111111111111111111111111111111111111111111111111111111;
    struct S { uint256 a; uint256[] xs; uint256 b; }
    S st;
    uint256[][] nested;
    uint256 after2 = 0x2222222222222222222222222222222222222222222222222222222222222222;

    constructor() {
        st.b = 0x3333333333333333333333333333333333333333333333333333333333333333;
    }

    function forge(uint256 which) external {
        uint256 slot;
        assembly {
            switch which
            case 0 { slot := arr.slot }
            case 1 { slot := add(st.slot, 1) }
            default { slot := nested.slot }
            sstore(slot, not(0))
        }
    }

    // The length word, the word after it, and the element at index 2^256 - 1 (the data's first slot minus one).
    function _look(uint256 slot) internal view returns (uint256 length, uint256 next, uint256 last) {
        assembly {
            length := sload(slot)
            next := sload(add(slot, 1))
            mstore(0, slot)
            last := sload(sub(keccak256(0, 32), 1))
        }
    }

    function slots() external pure returns (uint256 a, uint256 x, uint256 n) {
        assembly { a := arr.slot x := add(st.slot, 1) n := nested.slot }
    }

    function pushValue() external returns (uint256, uint256, uint256) {
        arr.push(7);
        uint256 s; assembly { s := arr.slot }
        return _look(s);
    }

    function pushEmpty() external returns (uint256, uint256, uint256) {
        arr.push();
        uint256 s; assembly { s := arr.slot }
        return _look(s);
    }

    function pushMember() external returns (uint256, uint256, uint256) {
        st.xs.push(9);
        uint256 s; assembly { s := add(st.slot, 1) }
        return _look(s);
    }

    function pushNested() external returns (uint256, uint256, uint256) {
        nested.push();
        uint256 s; assembly { s := nested.slot }
        return _look(s);
    }

    function pushNestedArray() external returns (uint256, uint256, uint256) {
        uint256[] memory a = new uint256[](1);
        a[0] = 5;
        nested.push(a);
        uint256 s; assembly { s := nested.slot }
        return _look(s);
    }

    function length() external view returns (uint256) { return arr.length; }
    function first() external view returns (uint256) { return arr[0]; }
    function pop() external returns (uint256) { arr.pop(); return arr.length; }
    function memberB() external view returns (uint256) { return st.b; }
    function afterAll() external view returns (uint256, uint256) { return (after1, after2); }
}
