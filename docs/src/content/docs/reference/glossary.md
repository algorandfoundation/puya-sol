---
title: "Glossary and EVM to AVM"
description: "The Algorand terms these pages use, and where each EVM concept goes when puya-sol compiles a contract."
---

## Glossary

| Term | Meaning |
|---|---|
| AVM | The Algorand Virtual Machine, which runs the compiled programs. puya-sol targets AVM version 13. |
| Application | A deployed contract: an approval program, a clear program, a state schema and an id. Each built contract is one application. |
| Application id | The number the network gives an application when it is created. In Solidity the application's address is 24 zero bytes followed by the id as 8 bytes. |
| Escrow (application account) | The Algorand account of an application, `sha512_256("appID" ++ id)`. It holds the application's Algo and assets and pays the minimum balance of its boxes. |
| Box | A named byte array of up to 32 KiB that an application stores. Solidity storage lives in boxes of up to 64 words; each box holds a minimum balance in the escrow. |
| Box reference | The name of a box a transaction declares it will touch. Each one also allows 2 KiB of box reads and writes. |
| Minimum balance | Algo an account must keep, for itself (0.1 Algo) and for what it holds: boxes, assets, applications created. |
| Microalgo | One millionth of an Algo. `msg.value` and balances are in microAlgos. |
| Transaction group | Up to 16 transactions that succeed or fail together. Value sent with a call is a payment placed before the call in its group. |
| Inner transaction | A transaction an application sends while it runs: a call to another contract, a payment, an asset operation. It succeeds or fails with the transaction that sent it. |
| Fee pooling | The fees of a group are pooled: a transaction may pay for others, and the compiler's inner transactions carry a fee of 0 that the outer transaction pays. |
| Opcode budget | The opcodes a program may run: 700 per application call, pooled over the group. |
| Scratch slots | 256 values per transaction that a program reads and writes, cleared when the transaction ends. Solidity memory lives in the top ones. |
| Logic signature | A stateless program that approves transactions, instead of a key signing them. See [logic signatures](logic-signatures.md). |
| ASA | An Algorand Standard Asset: a token the network itself tracks. See the [AVM library](avm-library.md). |
| Rekey | Handing an account's signing authority to another account or application. |
| ARC-4 | Algorand's ABI convention: method selectors and the encoding of arguments and return values. The default `--contract-abi arc4` profile follows it. |
| ARC-28 | Algorand's event convention: a log of a 4-byte selector and the ARC-4-encoded fields. |
| ARC-56 | The application specification: methods, events, state and structs of an application, in `<C>.arc56.json`. Clients and typed client generators read it. |
| AWST | Puya's input language, which the puya-sol frontend writes to `awst.json`. |
| Puya | The Algorand Foundation compiler backend that optimizes the program and emits TEAL. |
| TEAL | The AVM's assembly language; `.teal` files are its text, `.bin` files the assembled program. |
| LocalNet | A private Algorand network on your machine, started with `algokit localnet start`. |

## EVM to AVM at a glance

| On the EVM | With puya-sol on the AVM |
|---|---|
| A contract and its address | An application and its id; in Solidity its address is `bzero24 ++ itob(id)`, and its Algo sits in its escrow ([application addresses](../evm/application-addresses.md)) |
| Deployment runs the constructor | The create transaction installs the program; the constructor runs in a second call, `__postInit` ([deploying](../getting-started/deploying.md)) |
| Code is immutable, upgrades through proxies | The application cannot be updated or deleted; proxies work under `--delegate-calls`, their implementations under `--delegatable` |
| Storage slots | solc's slots, kept in boxes of 64 words, paid for by the escrow ([storage format](../internals/storage-format.md)) |
| Transient storage | Boxes deleted when the call ends ([transient words](../evm/transient-words.md)) |
| Memory | Scratch slots, 20 KiB by default (`--evm-memory-slots`) ([memory model](../internals/memory-model.md)) |
| Gas | The opcode budget, and fees in microAlgos ([costs and limits](costs-and-limits.md)) |
| `msg.value` in wei | A payment before the call in its group, in microAlgos |
| `msg.sender` | The sending account: 32 bytes under ARC-4, a 160-bit identity under `--contract-abi evm` ([address width](../evm/address-width.md)) |
| ABI-encoded calldata | ARC-4 methods by default, EVM ABI under `--contract-abi evm` ([choosing an ABI profile](../getting-started/compiling.md#choosing-an-abi-profile)) |
| Events | ARC-28 logs by default, solc's topics and data with `--events evm`; 1,024 bytes of logs per call |
| An external call | An inner application call; a failure aborts the whole transaction (no `catch`) |
| `delegatecall` | Transient copies of the target's program under `--delegate-calls` and `--delegatable` ([calls and delegate copies](../internals/calls-and-delegation.md)) |
| A contract calling itself | Transient copies under `--self-calls` |
| `block.timestamp`, `block.number` | The previous block's timestamp, the current round |
| `selfdestruct` | Sends the escrow's balance above its minimum balance to the beneficiary (the whole balance when the account holds nothing that raises the minimum); the application is not deleted |
| Precompiles | AVM opcodes where one exists; blake2f and point evaluation are compile errors ([precompiles](../evm/buffers-precompiles-calls.md)) |
| ERC-20 tokens | Ordinary contracts, or ASAs through the [AVM library](avm-library.md) |
| Externally owned account signatures | Ed25519 keys; Ethereum keys under `--contract-abi evm` through xchain accounts ([address identity](../evm/address-identity-evm.md)) |
