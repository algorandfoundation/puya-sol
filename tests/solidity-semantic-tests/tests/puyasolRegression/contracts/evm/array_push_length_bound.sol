// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// Every way to take the next element of a dynamic storage array. `forge` sets each length slot directly, so the
// forms can be called at lengths no sequence of pushes reaches.
contract ArrayPushLengthBound {
    struct S { uint256 a; uint8 b; }

    uint8[] small;
    uint256[] big;
    bool[] flags;
    S[] structs;
    uint256[][] nested;

    function forge(uint256 n) external {
        assembly {
            sstore(small.slot, n)
            sstore(big.slot, n)
            sstore(flags.slot, n)
            sstore(structs.slot, n)
            sstore(nested.slot, n)
        }
    }

    function lengths() external view returns (uint256, uint256, uint256, uint256, uint256) {
        return (small.length, big.length, flags.length, structs.length, nested.length);
    }

    function _small() internal view returns (uint256) { return small.length * 100 + small[small.length - 1]; }
    function _big() internal view returns (uint256) { return big.length * 100 + big[big.length - 1]; }
    function _flags() internal view returns (uint256) { return flags.length * 100 + (flags[flags.length - 1] ? 1 : 0); }
    function _structs() internal view returns (uint256) {
        S storage s = structs[structs.length - 1];
        return structs.length * 100 + s.a * 10 + s.b;
    }
    function _nested() internal view returns (uint256) {
        uint256[] storage inner = nested[nested.length - 1];
        return nested.length * 100 + inner.length * 10 + (inner.length == 0 ? 0 : inner[inner.length - 1]);
    }

    function pushOnly() external returns (uint256) { small.push(); return _small(); }
    function pushOnlyBig() external returns (uint256) { big.push(); return _big(); }
    function pushValue() external returns (uint256) { small.push(7); return _small(); }
    function pushValueBig() external returns (uint256) { big.push(7); return _big(); }
    function pushAssign() external returns (uint256) { small.push() = 7; return _small(); }
    function pushAssignBig() external returns (uint256) { big.push() = 7; return _big(); }
    function pushAdd() external returns (uint256) { small.push() += 7; return _small(); }
    function pushAddBig() external returns (uint256) { big.push() += 7; return _big(); }
    function pushPostIncrement() external returns (uint256) { small.push()++; return _small(); }
    function pushPreIncrement() external returns (uint256) { ++small.push(); return _small(); }
    function pushPostIncrementBig() external returns (uint256) { big.push()++; return _big(); }
    function pushPreIncrementBig() external returns (uint256) { ++big.push(); return _big(); }
    function pushDelete() external returns (uint256) { delete small.push(); return _small(); }
    function pushDeleteBig() external returns (uint256) { delete big.push(); return _big(); }
    function pushInTuple() external returns (uint256) {
        uint256 x;
        (small.push(), x) = (7, 9);
        return _small() + x * 10;
    }

    function flagOnly() external returns (uint256) { flags.push(); return _flags(); }
    function flagValue() external returns (uint256) { flags.push(true); return _flags(); }
    function flagAssign() external returns (uint256) { flags.push() = true; return _flags(); }

    function structOnly() external returns (uint256) { structs.push(); return _structs(); }
    function structValue() external returns (uint256) { structs.push(S(5, 6)); return _structs(); }
    function structField() external returns (uint256) { structs.push().a = 1; return _structs(); }
    function structFieldAdd() external returns (uint256) { structs.push().a += 1; return _structs(); }
    function structNarrowFieldAdd() external returns (uint256) { structs.push().b += 1; return _structs(); }

    function nestedOnly() external returns (uint256) { nested.push(); return _nested(); }
    function nestedValue() external returns (uint256) {
        uint256[] memory m = new uint256[](2);
        m[1] = 3;
        nested.push(m);
        return _nested();
    }
    function nestedPush() external returns (uint256) { nested.push().push(1); return _nested(); }
    function nestedPushAdd() external returns (uint256) { nested.push().push() += 1; return _nested(); }
}
