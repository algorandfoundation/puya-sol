// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// Every element operation on storage bytes whose length slot holds a forged length. `forge` writes the slot directly,
// so a data word keeps what an earlier call wrote there: the test runs the calls in the order of its table.
contract BytesPushLengthBound {
    bytes data;

    function forge(uint256 n) external {
        assembly { sstore(data.slot, add(mul(n, 2), 1)) }
    }

    // The slot word as given: a short value with bytes written past its length.
    function header(uint256 word) external {
        assembly { sstore(data.slot, word) }
    }

    // Data word `i` written by assembly, past the length.
    function dirty(uint256 i, uint256 v) external {
        assembly {
            mstore(0, data.slot)
            sstore(add(keccak256(0, 32), i), v)
        }
    }

    // The length slot, and the data word that holds the byte at index `at`.
    function _look(uint256 at) internal view returns (uint256 header, uint256 word) {
        assembly {
            header := sload(data.slot)
            mstore(0, data.slot)
            word := sload(add(keccak256(0, 32), div(at, 32)))
        }
    }

    function pushOnly(uint256 n) external returns (uint256, uint256) { data.push(); return _look(n); }
    function pushValue(uint256 n) external returns (uint256, uint256) { data.push(0x61); return _look(n); }
    function pushAssign(uint256 n) external returns (uint256, uint256) { data.push() = 0x62; return _look(n); }
    function popLast(uint256 n) external returns (uint256, uint256) { data.pop(); return _look(n - 1); }
    function setLast(uint256 n) external returns (uint256, uint256) { data[n - 1] = 0x63; return _look(n - 1); }
    function getLast(uint256 n) external view returns (bytes1) { return data[n - 1]; }
    function length() external view returns (uint256) { return data.length; }
}
