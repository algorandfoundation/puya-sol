# `tests/avm-stdlib/` — Solidity ↔ AVM stdlib regression suite

End-to-end tests for the Solidity-callable AVM standard library
exposed at [`src/libs/AVM.sol`](../../src/libs/AVM.sol), imported by user
contracts as `libs/AVM.sol`.

Each test compiles a small fixture that imports a subset of the
stdlib's libraries (`AVM`, `Crypto`, `Group`, `Txn`, `Global`, `Bits`, `IntMath`, `Scratch`), deploys
to localnet, and asserts the runtime opcodes do what they claim.

## Why a separate dir?

The semantic-test suite under
[`tests/solidity-semantic-tests/`](../solidity-semantic-tests/) is
imported from the upstream Solidity test corpus and tests Solidity
language features against EVM expectations. The AVM stdlib is a
*new* surface that doesn't have an EVM analogue — it exists to give
Solidity contracts access to Algorand-native primitives (ASAs, Falcon,
group transaction inspection, etc.). Keeping its tests outside the
semantic suite avoids polluting the EVM-divergence diff with
intentionally AVM-only behavior. The ASA intrinsics are also covered in the semantic suite's `tests/avmStdlib/`
category.

## Files

| File | Purpose |
|---|---|
| `conftest.py`               | Reuses the semantic-test `Harness` fixture; adds `tests/solidity-semantic-tests/` to `sys.path` so the `framework` module imports cleanly |
| `contracts/txn_global.sol`  | `Txn.sender / fee / firstValid / applicationId / numAppArgs / typeEnum / groupIndex`, `Global.currentApplicationId / Address / round / opcodeBudget / latestTimestamp / callerApplicationId`, `Account.minBalance / balance`, `Group.size` |
| `contracts/crypto_group.sol`| `Crypto.sha512_256 / sha3_256 / ed25519VerifyBare / falconVerify` (wrong key size), `Group.txnSender / txnReceiver / txnAmount / txnTypeEnum / txnFee` |
| `contracts/falcon_verify.sol` | `Crypto.falconVerify` of a valid signature; an earlier call of the group stages the key with `Scratch.storeBytes` |
| `falcon_det1024.json`       | The Falcon-1024 key, message and signature `falcon_verify.sol`'s test uses, and how they were made |
| `contracts/asa_lifecycle.sol` | `Asset.create / optIn / transfer / balance / totalSupply / destroy` round-trip |
| `contracts/txn_fields.sol`  | `Txn.lease / id / rekeyTo / onCompletion / appArg`, `Global.creatorAddress / groupId`, `Group.txnAssetAmount / txnAssetId / txnAssetReceiver` |
| `contracts/scratch_store.sol` | `Scratch.store` with `Scratch.loadSelf / load` of what it wrote |
| `contracts/scratch_bytes.sol` | `Scratch.storeBytes` with `Scratch.loadBytes` of what it wrote, from a later call of the group |
| `contracts/vrf_verify.sol`  | `Crypto.vrfVerify` |
| `contracts/int_math.sol`    | `IntMath.sqrt / sqrt64` against `math.isqrt`, over the whole uint256 and uint64 ranges |
| `test_avm_stdlib.py`        | pytest cases — one per primitive |

## Running

```bash
# From repo root, with localnet running:
python3 -m pytest -p no:cacheprovider tests/avm-stdlib/ -v   # never resets LocalNet
# The full validation runs it beside the suite: pytest tests/ ../solar ../avm-stdlib -n 2
# (from tests/solidity-semantic-tests)
```

xdist works: `-n auto` runs tests in parallel under separate output dirs.

## Adding a new intrinsic

1. Add the Solidity stub to [`src/libs/AVM.sol`](../../src/libs/AVM.sol)
   under the right library (`AVM`, `Crypto`, `Group`, `Txn`, `Global`, `Bits`, `IntMath`, `Scratch`).
   Body should revert as a safety net — the compiler intercept replaces
   the call before the body runs.
2. Register the exact signature in the `intrinsics` table of
   `AsaIntrinsics::descriptor` in
   [`src/builder/calls/AsaIntrinsics.cpp`](../../src/builder/calls/AsaIntrinsics.cpp);
   a new `IntrinsicKind` also needs a handler there (`handleAsaXxx` for ASA).
3. Add a test fixture + test here, importing the canonical `libs/AVM.sol`.
   A user library with the same name is ordinary Solidity, not an intrinsic.

## Expected values

Each expected value comes from what the test sent (the signing account, a fee, an amount, the group it built), from
algod (the confirmed round, the previous block's timestamp, balances, an asset's parameters) or from the opcode's
definition, never from a compile. `Global.opcodeBudget` is the exception: the budget left at a read depends on the
compiled program, so its test asserts the AVM's budget rules (700 per application call of the group, pooled, and
spent as the program runs) rather than a value.

The Falcon vector in `falcon_det1024.json` was made offline with `github.com/algorand/falcon` v0.1.0, the library and
version go-algorand's `falcon_verify` uses: `GenerateKey(seed)` and `SignCompressed(message)`, the seed being the
SHA-256 of the text the file names. Regenerating it needs Go with cgo; the test only reads the file.
