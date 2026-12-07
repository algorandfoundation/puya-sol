---
title: "Address width"
description: "What an `address` is in each ABI profile: 160 bits in the EVM profile, a 32-byte account in the ARC-4 profile."
---

## In short

- `--contract-abi evm`: an `address` is its 160-bit value, so storage packing and keccak/EIP-712 hashes match EVM.
- `--contract-abi arc4`: an `address` is the 32-byte AVM account; `uint160(addr)`, `bytes20(addr)`, `abi.encodePacked(addr)` and packing an address beside other fields in one slot are compile errors.
- In the ARC-4 profile a value that becomes an address from 160 bits (a 20-byte literal, `address(uint160)`, `address(bytes20)`, `address` of a number, `ecrecover`, a configured `block.coinbase`) is a warning: it names a keyless account. Constants that name their account exactly (zero, and values below 2^64, which are application addresses) do not warn.

## Details

Each program has one address width, set by its profile:

- **EVM profile** (`--contract-abi evm`): a Solidity `address` is its 160-bit value
  inside the program, so storage packing, keccak/EIP-712 domains and replays
  stay bit-exact. AVM identities appear only at the boundary (the xchain
  claim, the derived account `A(E)`, the application-address convention). An
  address packed beside other fields in one storage or transient slot keeps
  its low 20 bytes, as on EVM, and loses nothing: an address in this profile
  is always a 160-bit identity (an Ethereum address or an application's
  address). An Algorand account has no 160-bit form and never becomes an
  address: reading `msg.sender` for one reverts, and the `libs/AVM.sol` reads
  that would return one are compile errors (see [address
  identity](address-identity-evm.md)). Every address in the ARC-4 profile is the
  full account.
- **ARC-4 profile** (`--contract-abi arc4`): a Solidity `address` is the 32-byte
  AVM account end to end. It has no exact 20-byte or 160-bit form, so
  `uint160(addr)`, `bytes20(addr)`, `abi.encodePacked(addr)` and an address
  packed beside other fields in one storage or transient slot are compile
  errors (give the address a slot of its own, or compile with
  `--contract-abi evm`). The other direction compiles with a warning: a value
  that becomes an address from 160 bits (a 20-byte address literal `0x…`,
  `address(x)` of a `uint160`, a `bytes20` or a number, the result of
  `ecrecover`, a `block.coinbase` set with `--evm-coinbase`) names
  `bzero12 ++ its 20 bytes`, an account no one holds a key for. A constant
  that names its account exactly does not warn: zero (the zero address) and
  values below 2^64 (an application's address, `bzero24 ++ id`). Such a value
  still compares and hashes as on EVM; a payment to it is lost.
