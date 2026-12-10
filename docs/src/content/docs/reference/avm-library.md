---
title: "The AVM library (libs/AVM.sol)"
description: "Every function of the bundled Solidity library for Algorand operations: the AVM opcode or field it compiles to, its cost, what fails, and how the two ABI profiles differ."
---

puya-sol ships one Solidity file, `libs/AVM.sol`, for the Algorand operations that Solidity has no syntax for:
assets (ASAs), the AVM's hashes and signature checks, the fields of the current transaction and of its group, global
values, account balances, integer square roots, scratch space, explicit ARC-4 encoding, and the `LogicSig` base contract that makes a contract a
[logic signature](logic-signatures.md). The compiler replaces each call with the AVM operation named in the tables
below. The function bodies only revert, so the same source compiled by solc for an EVM fails at the first call.

## Importing it

```solidity
import "libs/AVM.sol";                    // every library
import {Txn, Global} from "libs/AVM.sol"; // or the ones you use
```

The compiler adds the directory that holds the bundled `libs/` to the import paths, so no option is needed (see
[`--import-path`](options.md#--import-path-path)). The build stages the file under `build/share/puya-sol/libs/`, and
`cmake --install` installs it with the compiler.

Only the bundled file counts. A copy imported from another path compiles its functions as their Solidity bodies,
which revert, and the compiler warns once per library:

```text
warning: library `Txn` declares AVM.sol intrinsics but is not the bundled libs/AVM.sol: its functions compile as
their Solidity bodies; import libs/AVM.sol
```

Every function is `internal`, so it can be called from any function of a contract or library. A small example, an
application whose creator alone may call `adminOnly`:

```solidity
// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

import {Global, Txn} from "libs/AVM.sol";

contract Admin {
    uint64 public calls;

    function adminOnly() external {
        require(Txn.sender() == Global.creatorAddress(), "not the creator");
        calls += 1;
    }
}
```

## The two ABI profiles

Under the default ARC-4 profile an `address` inside the program is a 32-byte Algorand account. Under
`--contract-abi evm` it is a 160-bit identity, as on an EVM chain (see [address width](../evm/address-width.md)), so
the functions that take or return an account behave differently:

| | `--contract-abi arc4` (default) | `--contract-abi evm` |
|---|---|---|
| `Txn.sender()` | `txn Sender`: the 32-byte account that sent the transaction. For an application caller this is its escrow account, not the `bzero24 ++ itob(appId)` value `msg.sender` holds. | `msg.sender`: the 160-bit identity. Reading it for an Algorand account (neither an application nor an xchain account `A(E)`) reverts. |
| `Global.currentApplicationAddress()` | `global CurrentApplicationAddress`: the application's escrow account, not `address(this)`. | `address(this)`: `bzero24 ++ itob(appId)`. |
| `Group.txnSender`, `Group.txnReceiver`, `Group.txnAssetReceiver`, `Group.txnRekeyTo`, `Group.txnCloseRemainderTo`, `Group.txnAssetCloseTo`, `Txn.rekeyTo`, `Txn.closeRemainderTo`, `Txn.assetCloseTo`, `Global.creatorAddress` | The 32-byte account. | Compile error: `Group.txnSender() returns an Algorand account, which has no 160-bit address under --contract-abi evm; use msg.sender for the caller and address(this) for this application`. |
| An `address` argument (`Asset.freeze`, `Asset.transfer`, `Asset.balance`, `Account.minBalance`, `Account.balance`) | An address whose first 24 bytes are zero and whose value is not zero names an application: the operation uses that application's escrow, and the call fails (`account application does not exist`) if there is none. Any other value is the account itself. | The same for an application address. A 160-bit identity E names its xchain account `A(E)` (see [address identity](../evm/address-identity-evm.md)). |
| `Txn.appArg(i)`, `Txn.numAppArgs()` | Argument 0 is the ARC-4 method selector, then one argument per parameter. | Argument 0 is the 4-byte keccak selector, argument 1 the EVM ABI body. |

`address(this)` passed as an argument is recognized and names this application's account in both profiles. The
[application addresses](../evm/application-addresses.md) page explains the `bzero24 ++ itob(appId)` convention.

## Before the first call: fees, budget and resources

- **Inner transactions are paid by the outer transaction.** `Asset.create`, `Asset.destroy`, `Asset.optIn`,
  `Asset.freeze` and `Asset.transfer` each submit one inner transaction with its fee set to 0. The AVM then takes the fee from the group's
  pooled fees, so the outer transaction's fee must cover its own minimum fee plus one minimum fee per inner
  transaction; otherwise the whole call fails.
- **Assets raise the application's minimum balance.** Creating an asset or opting into one adds 100,000 microAlgos
  to the minimum balance of the application's account; fund the account before the call.
- **The crypto functions cost more than one call's budget.** An application call has 700 opcodes of budget, pooled
  over the application calls of its group. `Crypto.ed25519VerifyBare` costs 1,900, `Crypto.falconVerify` 1,700 and
  `Crypto.vrfVerify` 5,700 opcodes, so a call that uses one needs more application calls in its group (each adds
  700) or [`--ensure-budget`](options.md#--ensure-budget-fn), which adds them from inside the program. A logic
  signature has its own budget (see [logic signatures](logic-signatures.md)).
- **Accounts and assets must be available.** As for any AVM program, an account or asset that a function reads or
  moves must be available to the transaction: listed in the reference arrays of the call or of another transaction
  in the group. `algokit-utils` fills them in when it simulates the call first.

## `Asset`: assets

Each write is one inner transaction sent by the application's account. "Fails" means the AVM rejects the inner
transaction, which fails the whole call.

| Function | AVM operation | Notes |
|---|---|---|
| `create(uint64 total, uint8 decimals, string name, string symbol) returns (uint64)` | inner `acfg` with `ConfigAssetTotal`, `ConfigAssetDecimals`, `ConfigAssetName`, `ConfigAssetUnitName`; `ConfigAssetManager`, `ConfigAssetReserve`, `ConfigAssetFreeze` and `ConfigAssetClawback` set to this application; returns `itxn CreatedAssetID` | The application holds all `total` units. Fails when `name` is over 32 bytes, `symbol` over 8 bytes or `decimals` over 19. |
| `create(uint64 total, uint8 decimals, string name, string symbol, bool defaultFrozen) returns (uint64)` | as above, plus `ConfigAssetDefaultFrozen` | With `true`, every holder is frozen on opt-in, so units move only by clawback, which this application controls. |
| `destroy(uint64 assetId)` | inner `acfg` naming `ConfigAsset` only | Fails unless this application is the asset's manager and the creator holds every unit. |
| `optIn(uint64 assetId)` | inner `axfer` of 0 units of the asset from this application to itself | Needed before the application can receive the asset. |
| `freeze(uint64 assetId, address holder, bool frozen)` | inner `afrz`: `FreezeAsset`, `FreezeAssetAccount`, `FreezeAssetFrozen` | Fails unless this application is the asset's freeze address. |
| `transfer(uint64 assetId, address from, address to, uint64 amount)` | inner `axfer`: `XferAsset`, `AssetReceiver`, `AssetAmount`, and `AssetSender` when it is a clawback; reads `asset_params_get AssetClawback` | If this application is the asset's clawback, every transfer is a clawback from `from` (also when `from` is the application, so a frozen holder can receive). Otherwise it is a plain send, which needs `from` to be this application. Fails when either side has not opted in, or when the sender holds too few units. |
| `balance(address holder, uint64 assetId) returns (uint64)` | `asset_holding_get AssetBalance` | 0 when `holder` has not opted in. |
| `totalSupply(uint64 assetId) returns (uint64)` | `asset_params_get AssetTotal` | 0 when the asset does not exist. |
| `decimals(uint64 assetId) returns (uint8)` | `asset_params_get AssetDecimals` | 0 when the asset does not exist. |
| `unitName(uint64 assetId) returns (string)` | `asset_params_get AssetUnitName` | Empty when the asset does not exist. |
| `name(uint64 assetId) returns (string)` | `asset_params_get AssetName` | Empty when the asset does not exist. |

Amounts are `uint64`, as on the AVM. The reads cost 1 opcode each.

An application that creates an asset and sends units of it:

```solidity
// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

import {Asset, Global, Txn} from "libs/AVM.sol";

contract Issuer {
    uint64 public asset;

    function create() external returns (uint64) {
        require(Txn.sender() == Global.creatorAddress(), "not the creator");
        require(asset == 0, "already created");
        asset = Asset.create(1_000_000, 6, "Example", "EXM");
        return asset;
    }

    function send(address to, uint64 amount) external {
        require(Txn.sender() == Global.creatorAddress(), "not the creator");
        Asset.transfer(asset, address(this), to, amount);
    }
}
```

The caller of `create` and of `send` pays two minimum fees (its own and the inner transaction's), and `to` must have
opted into the asset.

## `Crypto`: hashes and signatures

Solidity's `keccak256` and `sha256` compile to the AVM's `keccak256` and `sha256` and need no library.

| Function | AVM operation | Cost (opcodes) | Notes |
|---|---|---|---|
| `sha512_256(bytes data) returns (bytes32)` | `sha512_256` | 45 | SHA-512/256. |
| `sha3_256(bytes data) returns (bytes32)` | `sha3_256` | 130 | SHA3-256 (FIPS 202), not Ethereum's `keccak256`. |
| `ed25519VerifyBare(bytes data, bytes signature, bytes pubKey) returns (bool)` | `ed25519verify_bare` | 1,900 | An Ed25519 signature over `data` as given (the AVM's `ed25519verify`, which prefixes the program's hash, is not provided). False for a signature that does not verify; fails when `signature` is not 64 bytes or `pubKey` not 32. |
| `falconVerify(bytes data, bytes signature, bytes pubKey) returns (bool)` | `falcon_verify` | 1,700 | Deterministic Falcon-1024, compressed signature. False for any signature that does not verify; fails when `pubKey` is not 1,793 bytes. |
| `vrfVerify(bytes message, bytes proof, bytes pubKey) returns (bytes, bool)` | `vrf_verify VrfAlgorand` | 5,700 | ECVRF-ED25519-SHA512-Elligator2. Returns the 64-byte output and true for a valid proof, 64 zero bytes and false otherwise; fails when `proof` is not 80 bytes or `pubKey` not 32. |

## `Group`: the transactions of the group

Each `idx` is a position in the current group, from 0. An index at or past the group size fails the call. A field
that the transaction at `idx` does not have (the receiver of an application call, say) reads as zero or the zero
address.

| Function | AVM operation | Notes |
|---|---|---|
| `size() returns (uint64)` | `global GroupSize` | 1 for a transaction sent alone. |
| `txnSender(uint64 idx) returns (address)` | `gtxns Sender` | Compile error under `--contract-abi evm`. |
| `txnReceiver(uint64 idx) returns (address)` | `gtxns Receiver` | A payment's receiver. Compile error under `--contract-abi evm`. |
| `txnAmount(uint64 idx) returns (uint64)` | `gtxns Amount` | A payment's amount in microAlgos. |
| `txnAssetReceiver(uint64 idx) returns (address)` | `gtxns AssetReceiver` | An asset transfer's receiver. Compile error under `--contract-abi evm`. |
| `txnAssetAmount(uint64 idx) returns (uint64)` | `gtxns AssetAmount` | An asset transfer's amount. |
| `txnAssetId(uint64 idx) returns (uint64)` | `gtxns XferAsset` | An asset transfer's asset. |
| `txnApplicationId(uint64 idx) returns (uint64)` | `gtxns ApplicationID` | The application an application call calls. |
| `txnFee(uint64 idx) returns (uint64)` | `gtxns Fee` | |
| `txnTypeEnum(uint64 idx) returns (uint64)` | `gtxns TypeEnum` | 1 pay, 2 keyreg, 3 acfg, 4 axfer, 5 afrz, 6 appl. |
| `txnRekeyTo(uint64 idx) returns (address)` | `gtxns RekeyTo` | The sender's new authorizing address; the zero address when the transaction rekeys nothing. Compile error under `--contract-abi evm`. |
| `txnCloseRemainderTo(uint64 idx) returns (address)` | `gtxns CloseRemainderTo` | A payment's close-out account, which receives the sender's remaining Algos; the zero address when the payment closes nothing. Compile error under `--contract-abi evm`. |
| `txnAssetCloseTo(uint64 idx) returns (address)` | `gtxns AssetCloseTo` | An asset transfer's close-out account, which receives the sender's remaining units; the zero address when the transfer closes nothing. Compile error under `--contract-abi evm`. |

## `Txn`: the current transaction

| Function | AVM operation | Notes |
|---|---|---|
| `sender() returns (address)` | `txn Sender` | `msg.sender` under `--contract-abi evm` (see the profile table). |
| `fee() returns (uint64)` | `txn Fee` | |
| `firstValid() returns (uint64)` | `txn FirstValid` | |
| `lastValid() returns (uint64)` | `txn LastValid` | |
| `note() returns (bytes)` | `txn Note` | At most 4,096 bytes. |
| `lease() returns (bytes32)` | `txn Lease` | 32 zero bytes when the transaction sets none. |
| `typeEnum() returns (uint64)` | `txn TypeEnum` | Values as for `Group.txnTypeEnum`. |
| `groupIndex() returns (uint64)` | `txn GroupIndex` | 0 for a transaction sent alone. |
| `id() returns (bytes32)` | `txn TxID` | The 32 bytes the transaction id spells in base32. |
| `rekeyTo() returns (address)` | `txn RekeyTo` | The zero address when the transaction rekeys nothing. Compile error under `--contract-abi evm`. |
| `closeRemainderTo() returns (address)` | `txn CloseRemainderTo` | A payment's close-out account; the zero address when it closes nothing. Compile error under `--contract-abi evm`. |
| `assetCloseTo() returns (address)` | `txn AssetCloseTo` | An asset transfer's close-out account; the zero address when it closes nothing. Compile error under `--contract-abi evm`. |
| `applicationId() returns (uint64)` | `txn ApplicationID` | The application this transaction calls, 0 for one that calls none. A contract's code that reads the transaction runs after its create transaction (in `__postInit` or later), so there it equals `Global.currentApplicationId()`. |
| `onCompletion() returns (uint64)` | `txn OnCompletion` | 0 NoOp, 1 OptIn, 2 CloseOut, 3 ClearState, 4 UpdateApplication, 5 DeleteApplication. |
| `numAppArgs() returns (uint64)` | `txn NumAppArgs` | |
| `appArg(uint64 i) returns (bytes)` | `txnas ApplicationArgs` | An index at or past `numAppArgs()` fails the call. |

In a program built to run as a delegate copy (`--delegatable`, or a contract that calls itself under `--self-calls`),
the copy runs inside an inner application call. There `Txn.sender()` and `Txn.applicationId()` read the calling
context (the original sender, the storage application), `firstValid`, `lastValid` and `typeEnum` read the inner call,
whose values match, and every other `Txn` read, like the `Group` reads, `Txn.appArg` and `Scratch.load`, reads the
inner call and compiles with a warning: `Txn.note() in a program that runs as a delegate copy reads the inner call
that runs the copy, not the caller's transaction: use it only if that is the value you mean`.

## `Global`: global values

| Function | AVM operation | Notes |
|---|---|---|
| `currentApplicationId() returns (uint64)` | `global CurrentApplicationID` | In a delegate copy, the storage application's id. |
| `currentApplicationAddress() returns (address)` | `global CurrentApplicationAddress` | The escrow account; `address(this)` under `--contract-abi evm` (see the profile table). |
| `creatorAddress() returns (address)` | `global CreatorAddress` | The account that created the application. Compile error under `--contract-abi evm`. |
| `groupId() returns (bytes32)` | `global GroupID` | 32 zero bytes for a transaction sent alone. |
| `latestTimestamp() returns (uint64)` | `global LatestTimestamp` | The previous block's timestamp, in Unix seconds; the same value as `block.timestamp`. |
| `round() returns (uint64)` | `global Round` | The current round; the same value as `block.number`. |
| `opcodeBudget() returns (uint64)` | `global OpcodeBudget` | The budget left at the read. |
| `callerApplicationId() returns (uint64)` | `global CallerApplicationID` | The application that called this one by an inner transaction; 0 for a top-level call. |

## `Account`: balances

| Function | AVM operation | Notes |
|---|---|---|
| `balance(address account) returns (uint64)` | `balance` | In microAlgos. An application's address (24 zero bytes, then its id) reads its escrow and fails when no application has that id (the `address` argument row of [the two ABI profiles](#the-two-abi-profiles)). |
| `minBalance(address account) returns (uint64)` | `min_balance` | In microAlgos, read as `balance` reads its account. |

## `Bits`

| Function | AVM operation | Notes |
|---|---|---|
| `bitLength(uint256 x) returns (uint64)` | `bitlen` | The index of the highest set bit plus one, 0 for 0. One opcode, where EVM libraries compute the most significant bit with a binary search. |

```solidity
// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

import {Bits} from "libs/AVM.sol";

library BitMath {
    /// The index of the most significant set bit of x; x must not be 0.
    function msb(uint256 x) internal pure returns (uint256) {
        require(x != 0);
        return Bits.bitLength(x) - 1;
    }

    /// The index of the least significant set bit of x; x must not be 0.
    function lsb(uint256 x) internal pure returns (uint256) {
        require(x != 0);
        unchecked { return Bits.bitLength(x & (~x + 1)) - 1; }
    }
}
```

## `IntMath`: integer square roots

| Function | AVM operation | Notes |
|---|---|---|
| `sqrt(uint256 x) returns (uint256)` | `bsqrt` | The largest `r` with `r * r <= x`. Opcode cost 40, where a Babylonian loop (Uniswap V2, OpenZeppelin `Math.sqrt`) costs thousands of opcodes on the AVM. |
| `sqrt64(uint64 x) returns (uint64)` | `sqrt` | The same for a `uint64`. Opcode cost 4. |

The library is not named `Math`, so `import "libs/AVM.sol"` does not collide with a project's own `Math` library.
For example, the liquidity of a constant-product pool's first deposit:

```solidity
// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

import {IntMath} from "libs/AVM.sol";

library PoolMath {
    function initialLiquidity(uint256 amount0, uint256 amount1) internal pure returns (uint256) {
        return IntMath.sqrt(amount0 * amount1);
    }
}
```

## `Scratch`: scratch slots

Every transaction has 256 scratch slots, numbered 0 to 255, that start at 0 and are cleared when the transaction
ends. An application call can read, but not write, the slots of an earlier application call in the same group. A
slot holds either a `uint64` or bytes.

| Function | AVM operation | Notes |
|---|---|---|
| `store(uint64 slot, uint64 value)` | `stores` | |
| `loadSelf(uint64 slot) returns (uint64)` | `loads` | 0 for a slot never written. |
| `load(uint64 groupIndex, uint64 slot) returns (uint64)` | `gloadss` | A slot of the transaction at `groupIndex`, which must be an application call earlier in the group; any other index fails the call. 0 for a slot that call never wrote. |
| `storeBytes(uint64 slot, bytes value)` | `stores` | |
| `loadBytesSelf(uint64 slot) returns (bytes)` | `loads` | The slot must hold bytes: a slot that holds a `uint64`, or was never written, fails the call rather than giving empty bytes. |
| `loadBytes(uint64 groupIndex, uint64 slot) returns (bytes)` | `gloadss` | As `load`, for a slot written with `storeBytes`. |

A slot number over 255 fails the call. Each function costs 1 opcode.

**Which slots to use.** Slots 11 to 20 are reserved for this library: the compiler never writes them, and in every
program that calls a `Scratch` function they are kept from the backend, so they mean the same in every contract of a
group. The compiler uses the others for its own state when a program needs it:

| Slots | Used by the compiler for |
|---|---|
| 0 | the results of calls to other applications |
| 1 | the size of memory, when the program reads `msize` |
| 2 to 7 | the execution context of `--delegatable` and `--delegate-calls` programs |
| 8 | the flag that a constructor is running |
| 9, 10 | `--reentrant-calls` frames |
| 21 | the flag that transient storage needs cleaning |
| 256-N to 255 | Solidity memory, N = `--evm-memory-slots` (5 by default: 251 to 255) |

Nothing stops a `Scratch` call from naming one of those slots: the compiler does not check slot numbers, and a store
there overwrites the compiler's state, for example the program's own memory. Slots 22 to 255-N are not used by the
compiler today but are not reserved either.

A value staged by one call and read by a later call of the same group:

```solidity
// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

import {Scratch} from "libs/AVM.sol";

contract Staged {
    uint64 constant SLOT = 11;

    function stage(uint64 value) external {
        Scratch.store(SLOT, value);
    }

    /// `stageCall` is the group index of an earlier call of `stage`.
    function read(uint64 stageCall) external view returns (uint64) {
        return Scratch.load(stageCall, SLOT);
    }
}
```

## `ARC4`: explicit ARC-4 encoding

| Function | Use |
|---|---|
| `ARC4.encode(abi.encode(a, b, ...)) returns (bytes)` | The ARC-4 encoding of the values, with the widths of their Solidity types. |
| `abi.decode(ARC4.decode(data), (T1, T2, ...))` | The values that ARC-4 bytes `data` encode. |

Only these two nested shapes compile, and neither does any EVM ABI work; any other use of `ARC4.encode` or
`ARC4.decode` is a compile error. Cast integer literals to the width wanted on the wire (`uint16(1)`). See
[compiling contracts](../getting-started/compiling.md#choosing-an-abi-profile).

```solidity
// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

import {ARC4} from "libs/AVM.sol";

contract Wire {
    function roundTrip(uint16 a, address b) external pure returns (uint16, address) {
        bytes memory wire = ARC4.encode(abi.encode(a, b));
        return abi.decode(ARC4.decode(wire), (uint16, address));
    }
}
```

## `LogicSig`

`abstract contract LogicSig` and its modifier `logicsig` make a contract compile to a logic signature instead of an
application. See [logic signatures](logic-signatures.md), which also lists the functions of this library a logic
signature can call.

## What the library does not provide

These AVM operations have no function in `libs/AVM.sol` and no other Solidity spelling in puya-sol:

- assets: reconfiguring an asset (new manager, reserve, freeze or clawback address), closing out an asset holding
  (`AssetCloseTo`), and 8 of the 12 asset parameters (`AssetDefaultFrozen`, `AssetURL`, `AssetMetadataHash`,
  `AssetManager`, `AssetReserve`, `AssetFreeze`, `AssetClawback`, `AssetCreator`);
- inner transactions other than the asset operations above, Solidity's payments and calls: a payment that closes
  the account (`CloseRemainderTo`) or rekeys it, key registration, a raw application call, several inner transactions
  submitted as one group, and the fields of an inner transaction after it ran;
- boxes (contract storage uses them; there is no function to name one), the global and local state of applications,
  `app_params_get`, `acct_params_get`, `voter_params_get`, `online_stake` and `block`.

A logic signature reads its arguments as the parameters of its entry function (see
[logic signatures](logic-signatures.md)).
