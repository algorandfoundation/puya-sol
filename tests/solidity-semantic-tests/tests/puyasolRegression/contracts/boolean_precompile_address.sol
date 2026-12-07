// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

/// Solady's 2023 ECDSA.recover passes a boolean as the call address: `staticcall(gas(), eq(signatureLength, 65),
/// ...)` reaches precompile 1 (ecrecover) for a 65-byte signature and the code-less address 0 (success, no return
/// data) otherwise. A non-constant address took the application-call path: a bool operand puya could not cast
/// ("unsupported type cast (from: bool, to: bytes)", the full-compilation bench's Masquerade), and with the cast an
/// app call to "application 1" in place of ecrecover.
contract BooleanPrecompileAddress {
    /// Solady's assembly as is; the result stays the raw word (no `address`, so both ABI profiles compile it).
    function recover(bytes32 hash, bytes memory signature) internal view returns (uint256 result) {
        assembly {
            let m := mload(0x40)
            let signatureLength := mload(signature)
            mstore(0x00, hash)
            mstore(0x20, byte(0, mload(add(signature, 0x60))))
            mstore(0x40, mload(add(signature, 0x20)))
            mstore(0x60, mload(add(signature, 0x40)))
            result := mload(staticcall(gas(), eq(signatureLength, 65), 0x00, 0x80, 0x01, 0x20))
            if iszero(returndatasize()) {
                mstore(0x00, 0x8baa579f) // `InvalidSignature()`.
                revert(0x1c, 0x04)
            }
            mstore(0x60, 0)
            mstore(0x40, m)
        }
    }

    function recovered(bytes32 hash, bytes memory signature) external view returns (uint256) {
        return recover(hash, signature);
    }

    /// The call's success and return-data size on each path: 1 (ecrecover on zero input: invalid, no output) and 0.
    function probe(bool one) external view returns (uint256 ok, uint256 size) {
        assembly {
            mstore(0x00, 0)
            mstore(0x20, 0)
            mstore(0x40, 0)
            mstore(0x60, 0)
            ok := staticcall(gas(), iszero(iszero(one)), 0x00, 0x80, 0x00, 0x20)
            size := returndatasize()
        }
    }
}
