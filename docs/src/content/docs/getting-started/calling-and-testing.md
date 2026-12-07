---
title: "Calling, testing and troubleshooting"
description: "How clients call a compiled contract, how Solidity types appear in ARC-4, how to test a contract, and what the common errors mean."
---

## Calling a contract

Under the default ARC-4 profile, `<C>.arc56.json` describes the contract's methods, events and structs, and any
ARC-56 client can call it. The [tutorial](first-contract.md) uses `algokit-utils`' generic `AppClient`. AlgoKit also
generates a typed client from the file:

```bash
algokit generate client out/Counter.arc56.json --output counter_client.py
algokit generate client out/Counter.arc56.json --language typescript --output counter_client.ts
```

The Python client takes the application id of an application created as in the tutorial (the ARC-56 file lists no
bare create, so the generated factory cannot create it), and `__postInit` becomes `post_init`:

```python
from counter_client import CounterClient

client = CounterClient(algorand=algorand, app_id=created.app_id, default_sender=deployer.address)
client.send.post_init(args=(5,))
print(client.send.increment(args=(2,)).abi_return)
```

## Calling an EVM-profile contract

Under `--contract-abi evm` the ARC-56 file lists no methods: each call carries the 4-byte keccak selector in its first
application argument and the EVM ABI encoding of the arguments in the second, and the return log holds the EVM ABI
encoding of the results after the 4-byte ARC-4 return prefix. Encode them with any EVM ABI library; see
[wire conventions](../evm/wire-conventions.md).

[`--output-evm-abi`](../reference/options.md#--output-evm-abi) writes the file such a library works from,
`<Contract>.abi.json`: the JSON ABI solc gives for the contract. For this contract, saved as `Tally.sol`:

```solidity
// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

contract Tally {
    uint256 public total;

    function add(uint256 amount) external returns (uint256) {
        total += amount;
        return total;
    }
}
```

```bash
build/puya-sol --source Tally.sol --output-dir out --contract-abi evm --output-evm-abi --puya-path puya/.venv/bin/puya
```

the script below creates the application and calls it from `out/Tally.abi.json`, with `eth-abi` for the encoding
and `pycryptodome` for the keccak hash:

```python
import base64
import json
from pathlib import Path

from algokit_utils import AlgoAmount, AlgorandClient, AppCallParams, AppCreateParams, PaymentParams
from algosdk.logic import get_application_address
from algosdk.transaction import OnComplete
from Crypto.Hash import keccak
from eth_abi import decode, encode

out = Path("out")
abi = json.loads((out / "Tally.abi.json").read_text())
algorand = AlgorandClient.from_environment()  # LocalNet unless ALGOD_SERVER etc. are set
deployer = algorand.account.localnet_dispenser()

app_id = algorand.send.app_create(AppCreateParams(
    sender=deployer.address,
    approval_program=(out / "Tally.approval.bin").read_bytes(),
    clear_state_program=(out / "Tally.clear.bin").read_bytes(),
    schema={"global_ints": 0, "global_byte_slices": 0, "local_ints": 0, "local_byte_slices": 0},
)).app_id
algorand.send.payment(PaymentParams(
    sender=deployer.address, receiver=get_application_address(app_id), amount=AlgoAmount.from_algo(1)))


def spelled(parameter):
    """A parameter's type as its signature spells it: a tuple by its components, `(uint256,address)[]`."""
    kind = parameter["type"]
    if not kind.startswith("tuple"):
        return kind
    return "(" + ",".join(spelled(member) for member in parameter["components"]) + ")" + kind[len("tuple"):]


def call(name, *arguments):
    entry = next(e for e in abi if e["type"] == "function" and e["name"] == name)  # one of that name: no overloads
    inputs = [spelled(parameter) for parameter in entry["inputs"]]
    signature = f"{name}({','.join(inputs)})"
    selector = keccak.new(digest_bits=256, data=signature.encode()).digest()[:4]
    result = algorand.send.app_call(AppCallParams(
        sender=deployer.address, app_id=app_id, on_complete=OnComplete.NoOpOC,
        args=[selector, encode(inputs, arguments)]))
    returned = base64.b64decode(result.confirmation["logs"][-1])[4:]  # after the 4-byte return prefix
    return decode([spelled(parameter) for parameter in entry["outputs"]], returned)


print("add(2) ->", call("add", 2))
print("add(40) ->", call("add", 40))
print("total() ->", call("total"))
```

```text
add(2) -> (2,)
add(40) -> (42,)
total() -> (42,)
```

A contract with a constructor is created the same way and then constructed with one more call, `__postInit`, whose
signature and selector are in `artifact-manifest.json` under `lifecycle` ([deploying](deploying.md)). The JSON ABI
also lists events and custom errors; [the option's page](../reference/options.md#--output-evm-abi) says where the
program differs from what those entries describe.

## How Solidity types appear in ARC-4

The ARC-56 file names the ARC-4 type of each parameter, return value and event field. Under the ARC-4 profile a
parameter's type is:

| Solidity | ARC-4 type of a parameter |
|---|---|
| `bool` | `bool` |
| `uint8` to `uint64` | `uint64` (the declared width is checked when the call arrives) |
| an enum | `uint64` |
| `uint72` to `uint256` | the same width (`uint128`, `uint256`) |
| `int8` to `int64` | `uint64`, the value's 64-bit two's complement |
| `int72` to `int256` | the unsigned type of the same width, two's complement |
| `bytes1` to `bytes32` | `byte[1]` to `byte[32]` |
| `bytes`, `string` | `byte[]`, `string` |
| `address` | `address` (the 32-byte account) |
| arrays | the element type at its declared width, signed ones as solc spells them: `uint8[3]`, `uint32[]`, `int8[]` |
| a struct | a tuple, named in the file's `structs` (`(uint64,address)` as `Pair`) |
| a user-defined value type | its underlying type |

A return value or an event field keeps an unsigned width (`uint8` stays `uint8`) and widens a signed one to `uint256`;
several return values are a tuple. [Wire conventions](../evm/wire-conventions.md) has the details.

Overloads whose parameters map to the same ARC-4 types are a compile error
([ARC-4 overloads](../evm/arc4-overloads.md)).

## Testing a contract

Test a compiled contract the way it will run: deploy it to [LocalNet](first-contract.md) and send it transactions,
from a test framework such as pytest. `algokit localnet reset` starts from an empty chain. A call that only reads can
be simulated instead of sent (`algorand.new_group()`, the calls, then `.simulate()`), which costs no fee and records
nothing. The repository's own suites do this: `tests/solidity-semantic-tests/` compiles Solidity's semantic tests and
checks every call against the values solc's code returns on an EVM, and its `framework/` package holds the deploy and
call helpers they use.

## Troubleshooting

When a program fails, the node reports the program counter, such as `assert failed pc=232`. The ARC-56 file's
`sourceInfo` maps that counter to the failure's message, and `algokit-utils`' `AppClient` reports the message; the
same message is the comment of the failing line in `<C>.approval.teal`.

| Message | What it means |
|---|---|
| `constructor has not run` | A call arrived before `__postInit`. Call `__postInit` first, from the creator. |
| `only the app creator can finish the constructor`, `constructor already finished` | `__postInit` came from another account, or a second time. |
| `creation must be a NoOp call` | The create transaction had another `OnCompletion`. |
| `not payable` | Value was sent (a payment before the call) to a function that is not `payable`. |
| `invalid number of bytes for arc4.uint64` (or another type) | An argument is not encoded as the ARC-4 type the method declares. |
| `account application does not exist` | An `address` argument names an application id with no application. |
| `allocation exceeds modeled EVM memory`, `invalid Scratch index 256` | The call ran out of Solidity memory: raise `--evm-memory-slots`. |
| `a delegatable app needs a fresh creator` | A contract that creates delegate copies (it delegatecalls, calls a linked library or calls itself) was created by an account that has created an application before ([deploying](deploying.md#delegate-copies---delegatable---delegate-calls---self-calls)). |
| `dynamic cost budget exceeded` | The opcode budget ran out: add application calls to the group or use `--ensure-budget` ([costs and limits](../reference/costs-and-limits.md)). |
| An error about the group's fees | The call's fee does not cover its inner transactions. |
| `invalid Box reference`, `read budget exceeded`, `write budget exceeded` | The call does not name a box it touches, or names too few: let `algokit-utils` fill in the references. |
| `program logs too large`, `too many log calls` | More than 1,024 bytes or 32 logs in one call. |
| `attempt to re-enter` | A call re-entered an application already running in its call chain. |
| `appl depth (8) exceeded` | Application calls nested deeper than 8. |

At compile time:

| Message | What it means |
|---|---|
| `contract ... calls itself here, which an AVM application cannot do` | The contract calls itself with `this.f()` or `address(this).call`: compile with `--self-calls`, or make the call internal. |
| `[unapproved EVM divergence: <name>] ... pass --allow-divergence <name> to acknowledge this behavior` | The AVM cannot reproduce the feature exactly; read its entry under [EVM divergences](../evm/index.md) before accepting it. |
| `program <C> is N bytes ... hold at most 16384 bytes` (a warning) | The contract does not fit in one application ([program size](compiling.md#program-size)). |
