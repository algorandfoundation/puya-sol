// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

/// Solady's boolean call address (`staticcall(gas(), eq(signatureLength, 65), ...)`): when the comparison is false
/// the call reaches the code-less address 0, which succeeds with no return data whatever the input, here a `v`, `r`
/// and `s` in ecrecover's range from which no key can be recovered (no curve point has x = 5).
contract YulBooleanAddressInput {
    function probe(uint256 signatureLength, bytes32 hash, uint256 v, uint256 r, uint256 s)
        external view returns (uint256 ok, uint256 size)
    {
        assembly {
            let m := mload(0x40)
            mstore(0x00, hash)
            mstore(0x20, v)
            mstore(0x40, r)
            mstore(0x60, s)
            ok := staticcall(gas(), eq(signatureLength, 65), 0x00, 0x80, 0x00, 0x20)
            size := returndatasize()
            mstore(0x40, m)
            mstore(0x60, 0)
        }
    }
}
