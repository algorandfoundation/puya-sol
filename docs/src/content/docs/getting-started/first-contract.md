---
title: "Your first contract"
description: "Compile a Solidity contract, deploy it to LocalNet and call it."
---

This walks through compiling a small Solidity contract, deploying it to a local Algorand network and calling it
from Python. It assumes you have [built the compiler](building.md). The contract and the script are in the
repository, in [`examples/counter/`](https://github.com/algorandfoundation/puya-sol/tree/main/examples/counter).

You also need:

- Docker, which runs the local network;
- [AlgoKit](https://github.com/algorandfoundation/algokit-cli), which starts it: `pipx install algokit`, then
  `algokit localnet start`;
- Python 3.10 or newer with the client packages: `python3 -m pip install "algokit-utils>=4,<5" py-algorand-sdk`.

## 1. Write the contract

This is `examples/counter/Counter.sol`:

```solidity
// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

contract Counter {
    uint256 public count;
    address public owner;

    event Incremented(address caller, uint256 count);

    constructor(uint256 start) {
        count = start;
        owner = msg.sender;
    }

    function increment(uint256 amount) external returns (uint256) {
        count += amount;
        emit Incremented(msg.sender, count);
        return count;
    }
}
```

## 2. Compile it

From the repository root:

```bash
build/puya-sol \
  --source examples/counter/Counter.sol \
  --output-dir out \
  --puya-path puya/.venv/bin/puya
```

`out/` now holds:

| File | What it is |
|---|---|
| `Counter.approval.teal`, `Counter.clear.teal` | The AVM programs, as TEAL |
| `Counter.approval.bin`, `Counter.clear.bin` | The same programs, assembled |
| `Counter.arc56.json` | The [ARC-56](https://github.com/algorandfoundation/ARCs/blob/main/ARCs/arc-0056.md) app spec: methods, state, events |
| `awst.json` | The compiler's intermediate output, for debugging |
| `artifact-manifest.json`, `options.json`, `puya-sol.log` | What was written (lengths and hashes), the options handed to Puya, and the compile log |

By default a contract uses the ARC-4 ABI: each public function becomes an ARC-4 method, and clients call it through
the ARC-56 spec like any other Algorand application. (`--contract-abi evm` keeps Solidity's EVM ABI instead; see
[Compiling contracts](compiling.md).)

## 3. Deploy and call it

Three things differ from deploying on an EVM chain:

- **The constructor runs in a second call.** The create transaction only installs the program. Every constructor (and
  every non-constant state-variable initializer) becomes the method `__postInit`, with the constructor's
  parameters, which only the creator can call, once. Until then every other call is rejected.
- **Storage lives in boxes**, which hold a minimum balance, so the application account needs funding before the
  constructor writes `count`.
- **Calls name the boxes they touch.** `algokit-utils` works this out for you by simulating each call first.

This is `examples/counter/deploy.py`. It reads the programs from `out/` in the current directory, so with LocalNet
started run it from the repository root: `python3 examples/counter/deploy.py`.

```python
# SPDX-License-Identifier: MIT
from pathlib import Path

from algokit_utils import (AlgoAmount, AlgorandClient, AppClient, AppClientMethodCallParams, AppClientParams,
                           AppCreateParams, PaymentParams)

out = Path("out")
algorand = AlgorandClient.from_environment()  # LocalNet unless ALGOD_SERVER etc. are set
deployer = algorand.account.localnet_dispenser()

# 1. Create the application from the compiled programs (no constructor runs yet).
created = algorand.send.app_create(AppCreateParams(
    sender=deployer.address,
    approval_program=(out / "Counter.approval.bin").read_bytes(),
    clear_state_program=(out / "Counter.clear.bin").read_bytes(),
    schema={"global_ints": 1, "global_byte_slices": 0, "local_ints": 0, "local_byte_slices": 0},
))
app = AppClient(AppClientParams(
    app_spec=(out / "Counter.arc56.json").read_text(),
    algorand=algorand,
    app_id=created.app_id,
    default_sender=deployer.address,
))

# 2. Fund the application account: storage lives in boxes, which need a minimum balance.
algorand.send.payment(PaymentParams(
    sender=deployer.address, receiver=app.app_address, amount=AlgoAmount.from_algo(1)))

# 3. Run the constructor: `constructor(uint256 start)` becomes `__postInit(uint256)`.
app.send.call(AppClientMethodCallParams(method="__postInit", args=[5]))

# 4. Call it.
result = app.send.call(AppClientMethodCallParams(method="increment", args=[2]))
print("increment(2) ->", result.abi_return)
print("count() ->", app.send.call(AppClientMethodCallParams(method="count")).abi_return)
print("owner() ->", app.send.call(AppClientMethodCallParams(method="owner")).abi_return)
print("deployer ->", deployer.address)
```

```text
increment(2) -> 7
count() -> 7
owner() -> <your deployer address>
deployer -> <your deployer address>
```

`msg.sender` in the constructor was the deployer, so `owner` holds the deployer's Algorand address.

The two numbers in the script:

- **`global_ints: 1`** is the schema `Counter.arc56.json` lists under `state.schema`: one global integer,
  `__ctor_pending`, the flag that keeps every call but `__postInit` out until the constructor has run. The schema is
  fixed when the application is created, so create it with the one the ARC-56 file gives.
- **1 Algo of funding** covers the application account's minimum balance: 100,000 microAlgos for the account, plus
  2,500 + 400 per byte of name and content for each box. `count` and `owner` (slots 0 and 1) share one box with a
  32-byte name that holds two 32-byte words, so 2,500 + 400 x 96 = 40,900 microAlgos. The rest stays in the account;
  a contract that stores more needs more (see the [storage format](../internals/storage-format.md)).

## 4. Addresses and value

An `address` argument is an Algorand address, as the script's `owner` result is. Two cases differ from an EVM
chain:

- **A contract as an argument.** In Solidity a contract's address is 24 zero bytes followed by its 8-byte
  application id, so a client passes `encoding.encode_address(bytes(24) + app_id.to_bytes(8, "big"))` (with
  `from algosdk import encoding`). Payments go to the application's own account instead, `app.app_address`, as the
  script's funding payment does (see [application addresses](../evm/application-addresses.md)).
- **Sending value.** `msg.value` is the amount, in microAlgos, of a payment to the application placed immediately
  before the call in the same group. For a method declared `function deposit() external payable`:

  ```python
  group = algorand.new_group()
  group.add_payment(PaymentParams(
      sender=deployer.address, receiver=app.app_address, amount=AlgoAmount.from_micro_algo(5_000)))
  group.add_app_call_method_call(app.params.call(AppClientMethodCallParams(method="deposit")))
  group.send()
  ```

## On TestNet or MainNet

`AlgorandClient.from_environment()` connects to the node that `ALGOD_SERVER`, `ALGOD_PORT` and `ALGOD_TOKEN` name
when `ALGOD_SERVER` is set, and to LocalNet otherwise. Replace `localnet_dispenser()` with an account of your own,
such as `algorand.account.from_mnemonic(mnemonic=...)`, funded with enough Algo for the fees and the minimum
balances above (on TestNet, from its dispenser).

## Where to go next

- [Compiling contracts](compiling.md): multi-file projects, the two ABI profiles, and size limits.
- [Deploying contracts](deploying.md): the extra steps of contracts built with other options.
- [Calling, testing and troubleshooting](calling-and-testing.md): typed clients, how Solidity types appear in ARC-4,
  and what the common errors mean.
- [Costs and limits](../reference/costs-and-limits.md): fees, minimum balances, the opcode budget and the other
  limits a contract meets.
- [EVM divergences](../evm/index.md): what behaves differently on the AVM.
- [CLI reference](../reference/cli.md): every compiler option.
- [The AVM library](../reference/avm-library.md): assets, transaction fields and other Algorand operations from
  Solidity, and [logic signatures](../reference/logic-signatures.md).
