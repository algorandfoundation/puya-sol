// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

/// One calldata value in two argument positions of one call. Calldata is read-only, so each parameter reads the
/// same data; a callee that re-points its parameter changes neither the other parameter nor the caller's value.
library Pairs {
    function both(uint256[] calldata x, uint256[] calldata y) internal pure returns (uint256) { return x.length * 10 + y[0]; }
    function bothPublic(uint256[] calldata x, uint256[] calldata y) public pure returns (uint256) { return x.length * 10 + y[0]; }
}

contract PairBase {
    function over(uint256[] calldata x, uint256[] calldata y) internal pure virtual returns (uint256) { return x.length * 10 + y[0]; }
}

contract CalldataArgumentTwice is PairBase {
    using Pairs for uint256[];

    struct S { uint256 a; uint256[] items; }
    uint256 seen;

    modifier noted(uint256[] calldata x, uint256[] calldata y) { seen = x.length * 10 + y[0]; _; }

    function two(uint256[] calldata x, uint256[] calldata y) internal pure returns (uint256) { return x.length * 10 + y[0]; }
    function withScalar(uint256 a, uint256[] calldata x, uint256[] calldata y) internal pure returns (uint256) {
        return a + x.length * 10 + y[0];
    }
    function three(uint256[] calldata x, uint256[] calldata y, uint256[] calldata z) internal pure returns (uint256) {
        return x.length + y[0] + z[1];
    }
    function open(uint256[] calldata x, uint256[] calldata y) public pure returns (uint256) { return x.length * 10 + y[0]; }
    function structs(S calldata x, S calldata y) internal pure returns (uint256) { return x.a * 10 + y.items[0]; }
    function fixedArrays(uint256[3] calldata x, uint256[3] calldata y) internal pure returns (uint256) { return x[0] * 10 + y[2]; }
    function nestedArrays(uint256[][] calldata x, uint256[][] calldata y) internal pure returns (uint256) {
        return x.length * 10 + y[0][0];
    }
    function byteStrings(bytes calldata x, bytes calldata y) internal pure returns (uint256) { return x.length * 10 + uint8(y[0]); }
    function mixedLocations(uint256[] calldata x, uint256[] memory y) internal pure returns (uint256) { y[0] = 9; return x[0] * 10 + y[0]; }
    function repointing(uint256[] calldata x, uint256[] calldata y) internal pure returns (uint256) { x = x[1:]; return x.length * 10 + y[0]; }
    function passesOn(uint256[] calldata p) internal pure returns (uint256) { return two(p, p); }
    function over(uint256[] calldata x, uint256[] calldata y) internal pure override returns (uint256) { return super.over(x, y) + 1; }

    function internalCall(uint256[] calldata t) external pure returns (uint256) { return withScalar(1, t, t); }
    function threeTimes(uint256[] calldata t) external pure returns (uint256) { return three(t, t, t); }
    function publicFunction(uint256[] calldata t) external pure returns (uint256) { return open(t, t); }
    function libraryFunction(uint256[] calldata t) external pure returns (uint256) { return Pairs.both(t, t); }
    function boundFunction(uint256[] calldata t) external pure returns (uint256) { return t.both(t); }
    function publicLibraryFunction(uint256[] calldata t) external pure returns (uint256) { return Pairs.bothPublic(t, t); }
    function structValue(S calldata t) external pure returns (uint256) { return structs(t, t); }
    function fixedArray(uint256[3] calldata t) external pure returns (uint256) { return fixedArrays(t, t); }
    function nestedArray(uint256[][] calldata t) external pure returns (uint256) { return nestedArrays(t, t); }
    function byteString(bytes calldata t) external pure returns (uint256) { return byteStrings(t, t); }
    function modifierArguments(uint256[] calldata t) external noted(t, t) returns (uint256) { return seen; }
    function functionPointer(uint256[] calldata t) external pure returns (uint256) {
        function(uint256[] calldata, uint256[] calldata) internal pure returns (uint256) g = two;
        return g(t, t);
    }
    function memoryParameter(uint256[] calldata t) external pure returns (uint256) { return mixedLocations(t, t); }
    function nestedCall(uint256[] calldata t) external pure returns (uint256) { return passesOn(t); }
    function superCall(uint256[] calldata t) external pure returns (uint256) { return over(t, t); }
    function slices(uint256[] calldata t) external pure returns (uint256) { return two(t[1:], t[1:]); }
    function repointed(uint256[] calldata t) external pure returns (uint256) { return repointing(t, t) + t.length * 1000; }
}
