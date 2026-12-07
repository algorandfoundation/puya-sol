---
title: "Address words (ARC-4 profile)"
description: "How a 32-byte account is ABI-encoded and decoded under the ARC-4 profile, and `ARC4.decode`."
---

## In short

- In the ARC-4 profile an address in an ABI word is the whole 32-byte account; `abi.decode(abi.encode(a), (address))` is `a`.
- Encoded data and hashes match EVM only for accounts whose high 12 bytes are zero; an EVM decoder rejects or truncates any other account.
- In Yul, `mload` of an address reads the whole account, and a Yul value assigned to an address keeps its whole word (`a := not(0)` differs from `address(type(uint160).max)`). The same holds for an external function pointer's `f.address` assigned in Yul: the whole word must be zero or an application's address, or the assignment reverts; solc keeps the low 160 bits.
- To decode ARC-4 bytes, use `abi.decode(ARC4.decode(wire), (...))` with `ARC4` from `libs/AVM.sol`.
- In the EVM profile, Solidity sees an address's low 160 bits, as on EVM.

## Details

In the ARC-4 profile an address is a 32-byte AVM account,
and an ABI word holding an address is that whole account: ABI encoders
(`abi.encode*`, EVM calldata built for low-level calls, the re-encoded return
data of a low-level call, Yul words) write it, and ABI decoders (`abi.decode`,
the `--evm-calldata-routes` routers, low-level call returns) read the whole
word back, so `abi.decode(abi.encode(a), (address))` is `a`. Data and hashes
match EVM only for EVM-shaped addresses (12 zero bytes ++ 20); for any other
account the word's high 12 bytes are not zero, and an EVM decoder rejects or
truncates it. Typed memory holds the whole account too: Yul `mload` of an
address element or field reads the account (EVM: the 160-bit address). A Yul
value assigned to an address variable is its whole word, not its low 160 bits:
`a := not(0)` differs from `address(type(uint160).max)`. An external function
pointer's `f.address` assigned in Yul is likewise the whole word, which must be
an application's address (or zero) or the assignment reverts; solc cleans it to
160 bits. In the EVM profile,
Yul writes keep solc's word and Solidity uses see its low 160 bits, as on EVM.

ARC-4-encoded data (not EVM ABI words) decodes through the `ARC4.decode`
envelope from `libs/AVM.sol`:

```solidity
import {ARC4} from "libs/AVM.sol";

// `wire` holds ARC-4 bytes: a 32-byte account for each address.
(address owner, uint64 amount) = abi.decode(ARC4.decode(wire), (address, uint64));
address only = abi.decode(ARC4.decode(ARC4.encode(abi.encode(msg.sender))), (address));
```

`ARC4.decode` is a compile-time envelope, recognized only as the first
argument of `abi.decode`; the type list is the ARC-4 type, and the decoded
`address` is the full 32-byte account.
