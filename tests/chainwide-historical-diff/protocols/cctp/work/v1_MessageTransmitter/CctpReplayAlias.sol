// SPDX-License-Identifier: Apache-2.0
pragma solidity ^0.8.0;

/// CCTP chaindiff (P3): contract addresses inside messages, mapped between a system contract's AVM app identity
/// and its historical EVM address. Two write-once tables in the calling contract's storage, at hashed slots.
library CctpReplayAlias {
    bytes32 internal constant TO_EVM = keccak256("cctp-replay.alias.to-evm");
    bytes32 internal constant TO_APP = keccak256("cctp-replay.alias.to-app");

    function _get(bytes32 table, address key) private view returns (address r) {
        bytes32 slot = keccak256(abi.encode(key, table));
        assembly { r := sload(slot) }
    }

    /// an address as written into a message: a system contract's historical EVM address
    function toEvm(address a) internal view returns (address) {
        address r = _get(TO_EVM, a);
        return r == address(0) ? a : r;
    }

    /// an address read from a message: the local contract it names, when it names one
    function toApp(address a) internal view returns (address) {
        address r = _get(TO_APP, a);
        return r == address(0) ? a : r;
    }

    function set(address app, address evm) internal {
        bytes32 s1 = keccak256(abi.encode(app, TO_EVM));
        bytes32 s2 = keccak256(abi.encode(evm, TO_APP));
        assembly {
            if or(sload(s1), sload(s2)) { revert(0, 0) }
            sstore(s1, evm)
            sstore(s2, app)
        }
    }
}
