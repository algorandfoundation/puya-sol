# Algorand Solidity

Solidity → AVM (Algorand) compiler. Translates `.sol` source through Solidity's frontend to AWST (Puya compiler's tree-shaped entry IR), then hands off to [`puya`](https://github.com/algorandfoundation/puya) for AWST → TEAL lowering.

```mermaid
flowchart LR
    sol[".sol"] -->|puya-sol| awst["AWST JSON"]
    awst -->|puya| out["TEAL + ARC-56"]
```

The compiler targets **AVM 13** with upstream Puya (5.10.1 plus later `main`
commits, pinned in the [`puya/`](puya/) submodule). A compiled program runs on a network at consensus version v42 or
later, the first with AVM 13: MainNet, TestNet and a current AlgoKit LocalNet are.

## Status

Pre-release, and not audited. Solidity compiles with solc's semantics (the pinned solc 0.8.39 front end); what the
AVM cannot reproduce is a compile error unless accepted by name, and the differences that remain are documented:
[known limitations](docs/src/content/docs/reference/known-limitations.md),
[EVM divergences](docs/src/content/docs/evm/index.md) and
[security considerations](docs/src/content/docs/reference/security-considerations.md) for deployers and auditors.

## Quick start

You need Git, a C++23 compiler (GCC 13.3 or Clang 19.1.1, or newer), CMake 3.21.3 or newer, Boost 1.83 or newer and
[uv](https://docs.astral.sh/uv/); [building](docs/src/content/docs/getting-started/building.md) has the details.

```bash
git clone https://github.com/algorandfoundation/puya-sol.git
cd puya-sol
git submodule update --init --recursive
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j$(nproc)
cd puya && uv sync && cd ..

build/puya-sol --source examples/counter/Counter.sol --output-dir out --puya-path puya/.venv/bin/puya
```

`out/` then holds the TEAL programs, their assembled form and the ARC-56 app spec.
[Your first contract](docs/src/content/docs/getting-started/first-contract.md) walks through this example
([`examples/counter/`](examples/counter/)): it compiles the contract, deploys it to a local network and calls it.

## Documentation

The documentation lives in [`docs/src/content/docs/`](docs/src/content/docs/) as plain Markdown and builds into a site with [Astro Starlight](https://starlight.astro.build/):

- [Building](docs/src/content/docs/getting-started/building.md) and [compiling a contract](docs/src/content/docs/getting-started/compiling.md)
- [EVM divergences](docs/src/content/docs/evm/index.md): what behaves differently on the AVM, and why
- [Architecture](docs/src/content/docs/internals/architecture.md), [memory model](docs/src/content/docs/internals/memory-model.md), [storage format](docs/src/content/docs/internals/storage-format.md)
- [Testing](docs/src/content/docs/contributing/testing.md) and the [semantic test guide](tests/solidity-semantic-tests/README.md)
- [Reporting a vulnerability](SECURITY.md)

To preview the site locally (Node 22.22 or newer):

```bash
cd docs
npm ci
npm run dev      # or `npm run build` into build/docs-site
```

A build also writes `llms.txt`, `llms-small.txt` and `llms-full.txt` (every page's Markdown in one file) for LLM tools, into the site and into [`docs/llms/`](docs/llms/).

## License

puya-sol is free software under the GNU General Public License, version 3 or later ([`LICENSE`](LICENSE)), with an
exception for what it writes when it compiles contracts: the programs and files it outputs are yours, under terms of
your choice. The library contracts import, `src/libs/AVM.sol`, is under the MIT License. [`NOTICE.md`](NOTICE.md) has
the exact terms and the third-party software the build and the tests use.
