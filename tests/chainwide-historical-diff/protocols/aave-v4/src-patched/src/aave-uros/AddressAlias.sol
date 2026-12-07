// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

/// AAVE-UROS SPIKE (P5): EIP-712 struct fields that name a system contract. On the AVM a contract's address is
/// its app-id identity, not the EVM address users signed for, so the struct hash would differ and historical
/// signatures would not verify. Each signature-verifying contract keeps, in its own storage, a write-once table
/// from app identity to historical EVM address (set by the deployer); struct hashes map every address field
/// through it. Accounts outside the system have no entry: their AVM address already encodes to the same word.
library AaveUrosAddressAlias {
  /// keccak256("aave-uros.eip712.address-alias")
  bytes32 internal constant SEED = 0x9fdb1321579bf35e493e773180641c0658d23715d1200011216a1d5090bb80c3;

  function slot(address avm) internal pure returns (bytes32) {
    return keccak256(abi.encode(avm, SEED));
  }

  /// The address as the signer saw it: the recorded EVM address, or `avm` itself when there is none.
  function evm(address avm) internal view returns (address r) {
    bytes32 s = slot(avm);
    assembly {
      r := sload(s)
    }
    if (r == address(0)) r = avm;
  }

  /// Record once; a second write for the same key reverts.
  function set(address avm, address evmAddress) internal {
    bytes32 s = slot(avm);
    assembly {
      if sload(s) {
        revert(0, 0)
      }
      sstore(s, evmAddress)
    }
  }
}
