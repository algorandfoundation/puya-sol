---
title: "Selectors and interface IDs (ARC-4 profile)"
description: "ARC-4 selectors and interface IDs differ from solc's keccak values, and how to get solc's."
---

## In short

- In the ARC-4 profile `f.selector` is the ARC-4 selector (SHA-512/256), and `type(I).interfaceId` is the XOR of those: `type(IERC165).interfaceId` is `0x4e22a3ba`, not `0x01ffc9a7`.
- `supportsInterface(type(I).interfaceId)` works; hard-coded EVM interface IDs and the selector in `abi.encodeCall`/`abi.encodeWithSignature`/`abi.encodeWithSelector` payloads do not match it.
- `--evm-selectors` or `--contract-abi evm` use solc's keccak selectors and interface IDs.

## Details

In the ARC-4 profile `f.selector` is the method's ARC-4 selector (the first 4
bytes of SHA-512/256 over its ARC-4 signature), so `type(I).interfaceId`, the
XOR of those selectors, is not solc's EIP-165 value: `type(IERC165).interfaceId`
is `0x4e22a3ba`, not `0x01ffc9a7`. These values agree with each other
(`supportsInterface(type(I).interfaceId)` works), but not with a hard-coded EVM
constant (`interfaceId == 0x01ffc9a7`, OpenZeppelin-style `_INTERFACE_ID_*`
literals) nor with the first four bytes of a payload built by `abi.encodeCall`,
`abi.encodeWithSignature` or `abi.encodeWithSelector(X.f.selector, ...)`, which
carry solc's selector (see the low-level call entry in [Other standing
entries](other-entries.md)). `--evm-selectors`
and `--contract-abi evm` use solc's keccak selectors and interface IDs, as on
EVM.

Other selector values follow the same rule. An event's `E.selector` is the 32-byte SHA-512/256 of its ARC-28
signature, the selector its log starts with. A custom error's `E.selector`, like the first 4 bytes of its revert
payload, is the first 4 bytes of SHA-512/256 over solc's error signature (`E(uint256)`). `--evm-selectors` and
`--contract-abi evm` give keccak values for both.
