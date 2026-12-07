// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

// User names that are, or were, puya-sol's own generated local names. Generated locals carry `~`, which no Solidity
// or Yul identifier contains, so none of these can meet a temp the lowering creates in the same frame.
contract GeneratedNameCollisions {
    uint256 public stored;

    // GenerateLendingPools (0.6.12) names its parameters _param1.._param4; an unnamed one is `~param0` now.
    function lend(uint256, uint256 _param1, uint256 _param2) external pure returns (uint256) {
        return _param1 * 10 + _param2;
    }

    function checkedTemps(uint256 __checked_0, uint256 __checked_1) external pure returns (uint256) {
        return __checked_0 + __checked_1 * 2;
    }

    function tuples(uint256 __tuple_destination, uint256 __tuple_0) external pure returns (uint256, uint256) {
        (uint256 a, uint256 b) = (__tuple_0, __tuple_destination);
        (a, b) = (b + 1, a + 2);
        return (a, b);
    }

    function calldataNames(bytes calldata __cd_blob, uint256 __seq_0) external pure returns (uint256) {
        return __cd_blob.length + __seq_0 + uint8(__cd_blob[0]);
    }

    function yulNames(uint256 v) external pure returns (uint256 r) {
        assembly {
            let __checked_0 := add(v, 1)
            let _param1 := mul(__checked_0, 3)
            let __memrange_0 := mload(0x40)
            mstore(__memrange_0, _param1)
            r := mload(__memrange_0)
        }
    }

    function locals(uint256 x) external returns (uint256) {
        uint256 total = x;
        for (uint256 i = 0; i < 3; i++) {
            uint256 __word_0 = i * 2;
            total += __word_0;
        }
        stored = total;
        return total;
    }
}
