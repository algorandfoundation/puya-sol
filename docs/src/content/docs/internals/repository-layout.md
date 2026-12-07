---
title: "Repository layout"
description: "What each top-level folder of the repository holds."
---

| Path | Purpose |
|---|---|
| [`src/`](https://github.com/algorandfoundation/puya-sol/tree/main/src) | C++ frontend — Solidity AST → AWST builder, runner, JSON serializer |
| [`src/libs/AVM.sol`](https://github.com/algorandfoundation/puya-sol/blob/main/src/libs/AVM.sol) | Bundled Solidity facade for Algorand-native operations |
| [`tests/solidity-semantic-tests/`](https://github.com/algorandfoundation/puya-sol/tree/main/tests/solidity-semantic-tests) | Solidity semantic-test harness and compiler regressions |
| [`tests/avm-stdlib/`](https://github.com/algorandfoundation/puya-sol/tree/main/tests/avm-stdlib) | Algorand-native standard-library regressions |
| [`tests/chainwide-historical-diff/`](https://github.com/algorandfoundation/puya-sol/tree/main/tests/chainwide-historical-diff) | Historical EVM/AVM differential replayer, its cases and the protocol builds measured by the size tables |
| [`tests/sizes/`](https://github.com/algorandfoundation/puya-sol/tree/main/tests/sizes) | Committed bytecode-size tables and their tooling |
| [`tests/solar/`](https://github.com/algorandfoundation/puya-sol/tree/main/tests/solar) | Tests derived from Solar and the projects around it: Solady against its assembly-free port (sizes), and probes of the places where Solar deliberately differs from solc |
| [`tests/syntax-corpus/`](https://github.com/algorandfoundation/puya-sol/tree/main/tests/syntax-corpus) | The frontend run over solc's syntax tests, with the two tables of recorded outcomes |
| [`tests/delegatecall/`](https://github.com/algorandfoundation/puya-sol/tree/main/tests/delegatecall) | `delegatecall` emulation on a dev node (`--delegatable`, `--delegate-calls`) |
| [`tests/cpp/`](https://github.com/algorandfoundation/puya-sol/tree/main/tests/cpp), [`tests/cmake/`](https://github.com/algorandfoundation/puya-sol/tree/main/tests/cmake) | C++ unit tests and CMake script tests of the driver, run by `ctest` |
| [`tests/cli-validation/`](https://github.com/algorandfoundation/puya-sol/tree/main/tests/cli-validation), [`tests/arc4-stdlib/`](https://github.com/algorandfoundation/puya-sol/tree/main/tests/arc4-stdlib) | Sources those `ctest` tests compile: option validation, the divergence policy, ARC-4 standard-library checks |
| [`examples/`](https://github.com/algorandfoundation/puya-sol/tree/main/examples) | Contracts to start from, with the scripts that deploy and call them: the tutorial's counter |
| [`cmake/`](https://github.com/algorandfoundation/puya-sol/tree/main/cmake) | Build checks: the pinned Solidity checkout and build, the build manifest |
| [`docs/`](https://github.com/algorandfoundation/puya-sol/tree/main/docs) | Documentation site (Astro Starlight); pages under `docs/src/content/docs/` |
| [`solidity/`](https://github.com/algorandfoundation/puya-sol/tree/main/solidity) | Submodule — Solidity compiler frontend (AST + type checker) |
| [`puya/`](https://github.com/algorandfoundation/puya-sol/tree/main/puya) | Submodule — Python AWST → TEAL backend |
| `build/` | CMake build output (gitignored) |
