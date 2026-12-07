// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

error Stop(uint256 code);

/// Each operand of an expression is evaluated where solc evaluates it. Expectations: solc 0.8.38 on py-evm, per
/// pipeline where the two differ (the legacy pipeline evaluates the right operand of a binary operation first).
/// Every function sets the state it reads.
contract OperandEvaluationOrder {
    struct S { uint256 x; uint256[] arr; }
    uint256 total;
    bytes32 word;
    S st;
    mapping(uint256 => mapping(uint256 => uint256)) grid;
    uint256[] list;
    bool quiet; // never set: failOne and failTwo always revert, behind a test solc cannot fold

    function burn() internal returns (uint256) { total -= 1; return total; }
    function fail(uint256 code) internal pure returns (uint256) { if (code > 0) revert Stop(code); return code; }
    function failOne() internal view returns (uint256) { if (!quiet) revert Stop(1); return 1; }
    function failTwo() internal view returns (uint256) { if (!quiet) revert Stop(2); return 2; }
    function setWord() internal returns (uint256) { word = bytes32(uint256(0xff) << 248); return 0; }
    function pointer() internal returns (S storage) { total -= 1; return st; }

    // The base of an index access is a value: it is read before the index runs.
    function byteOfWord() external returns (bytes1) { word = bytes32(uint256(0x11) << 248); return word[setWord()]; }
    function byteOfLocal(bytes32 w, bytes32 v) external pure returns (bytes1) { return w[uint256(w = v) & 0]; }

    // The keys of a nested mapping run base first.
    function cell(uint256 a, uint256 b) external view returns (uint256) { return grid[fail(a)][fail(b)]; }
    function keyThenKey(uint256 a) external returns (uint256) {
        total = 2;
        grid[1][1] = a;
        grid[1][2] = a + 1;
        grid[2][1] = a + 2;
        return grid[burn()][total];
    }

    // A storage reference given by a call, beside a later component that reads what the call wrote.
    function viaPointer() external returns (uint256[] memory, uint256) {
        total = 10;
        delete st.arr;
        st.arr.push(3);
        return (pointer().arr, total - 1);
    }
    function viaPointerValue() external returns (uint256, uint256) {
        total = 10;
        st.x = 4;
        return (pointer().x, total - 1);
    }

    // The operands of a binary operation, of a comparison and of a compound assignment.
    function failures() external view returns (uint256) { return failOne() + failTwo(); }
    function failuresCompared() external view returns (bool) { return failOne() < failTwo(); }
    function sum(uint256 a, uint256 b) external pure returns (uint256) { return fail(a) + fail(b); }
    function writeThenRead() external returns (uint256) { total = 10; return burn() + (total - 1); }
    function readThenWrite() external returns (uint256) { total = 10; return (total - 1) + burn(); }
    function localWrite() external pure returns (uint256) { uint256 y = 1; return y + (y = 2); }
    function compare() external returns (bool) { total = 10; return burn() < total; }
    function compound() external returns (uint256) { total = 10; total += burn(); return total; }
    function element() external returns (uint256) {
        delete list;
        list.push(3);
        list.push(4);
        total = 1;
        return list[total] * 10 + burn();
    }

    // An assignment evaluates its value, then the destination's index.
    function indexAfterValue() external returns (uint256, uint256) {
        delete list;
        list.push(0);
        list.push(0);
        total = 2;
        list[total - 1] = burn();
        return (list[0], list[1]);
    }

    // The condition of a conditional and the left side of `&&` run before what follows.
    function conditional() external returns (uint256) { total = 10; return (burn() > 5 ? total : 0) + total; }
    function shortCircuit() external returns (bool) {
        total = 10;
        return (burn() == 9 && total == 9) == (total == 9);
    }
}
