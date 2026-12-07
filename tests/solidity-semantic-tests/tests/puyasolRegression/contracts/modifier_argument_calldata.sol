// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

/// A modifier argument that assigns a parameter, seen from outside the layer that evaluates it. The layers below
/// get the assigned value. Under legacy so does every later run of a repeated body; under IR each run starts from
/// the argument. The function's caller keeps its own variable on both.
struct Pair {
    uint256 a;
    uint256 b;
}

contract ArgumentCalldata {
    uint256 public trace;
    modifier twice() {
        _;
        _;
    }
    modifier takes(uint256 k) {
        trace = trace * 10 + (k % 10);
        _;
    }
    modifier takesArray(uint256[] memory m) {
        trace = trace * 10 + m.length;
        _;
    }
    modifier after_() {
        _;
        trace = trace * 10 + 9;
    }
    function reset() external {
        trace = 0;
    }
    function grow(uint256[] memory x) internal pure returns (uint256[] memory y) {
        y = new uint256[](x.length + 1);
    }

    // A calldata array assigned in the argument of the inner and of the outer modifier of a repeated body.
    function inner(uint256[] calldata c) external twice takes((c = c[1:]).length) returns (uint256) {
        return c.length;
    }
    function outer(uint256[] calldata c) external takes((c = c[1:]).length) twice returns (uint256 r) {
        r = r * 10 + c.length;
    }

    // The caller's variable after an internal call whose modifier argument assigns the parameter.
    function sliced(uint256[] calldata c) internal takes((c = c[1:]).length) returns (uint256) {
        return c.length;
    }
    function calldataCaller(uint256[] calldata c) external returns (uint256, uint256) {
        uint256 n = sliced(c);
        return (n, c.length);
    }
    function slicedUnderLink(uint256[] calldata c) internal after_ takes((c = c[1:]).length) returns (uint256) {
        return c.length;
    }
    function calldataLinkCaller(uint256[] calldata c) external returns (uint256, uint256) {
        uint256 n = slicedUnderLink(c);
        return (n, c.length);
    }
    function publicEntry(uint256[] calldata c) public takes((c = c[1:]).length) returns (uint256) {
        return c.length;
    }
    function publicCaller(uint256[] calldata c) external returns (uint256, uint256) {
        uint256 n = publicEntry(c);
        return (n, c.length);
    }
    function second(Pair calldata p, Pair calldata q) internal takes((p = q).a) returns (uint256) {
        return p.a;
    }
    function structCaller(Pair calldata p, Pair calldata q) external returns (uint256, uint256) {
        uint256 n = second(p, q);
        return (n, p.a);
    }
    function grown(uint256[] memory x) internal takesArray(x = grow(x)) returns (uint256) {
        return x.length;
    }
    function memoryCaller(uint256[] memory x) external returns (uint256, uint256) {
        uint256 n = grown(x);
        return (n, x.length);
    }
    function swapped(uint256[] memory x, uint256[] memory y) internal takesArray(x = y) returns (uint256) {
        return x[0];
    }
    function swapCaller(uint256[] memory x, uint256[] memory y) external returns (uint256, uint256) {
        uint256 n = swapped(x, y);
        return (n, x[0]);
    }
    function doubled(bytes memory b) internal takes((b = bytes.concat(b, b)).length) returns (uint256) {
        return b.length;
    }
    function bytesCaller(bytes memory b) external returns (uint256, uint256) {
        uint256 n = doubled(b);
        return (n, b.length);
    }
    function bumped(uint256 a) internal takes(a = a + 1) returns (uint256) {
        return a;
    }
    function valueCaller(uint256 a) external returns (uint256, uint256) {
        uint256 n = bumped(a);
        return (n, a);
    }

    // The caller's variable after an internal call whose body runs twice.
    function slicedTwice(uint256[] calldata c) internal twice returns (uint256 r) {
        r = r * 10 + c.length;
        c = c[1:];
    }
    function twiceCaller(uint256[] calldata c) external returns (uint256, uint256) {
        uint256 n = slicedTwice(c);
        return (n, c.length);
    }
    function pointedTwice(uint256[] memory x) internal twice returns (uint256 r) {
        r = r * 10 + x.length;
        x = new uint256[](1);
    }
    function twiceMemoryCaller(uint256[] memory x) external returns (uint256, uint256) {
        uint256 n = pointedTwice(x);
        return (n, x.length);
    }
    function slicedTwiceByArgument(uint256[] calldata c) internal twice takes((c = c[1:]).length) returns (uint256) {
        return c.length;
    }
    function twiceArgumentCaller(uint256[] calldata c) external returns (uint256, uint256) {
        uint256 n = slicedTwiceByArgument(c);
        return (n, c.length);
    }
    function writtenTwice(uint256[] memory x) internal twice returns (uint256 r) {
        r = r * 10 + x[0];
        x[0] += 1;
    }
    function writeCaller(uint256[] memory x) external returns (uint256, uint256) {
        uint256 n = writtenTwice(x);
        return (n, x[0]);
    }
}
