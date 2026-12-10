---
title: "Building from source"
description: "Build the puya-sol frontend and set up the Puya backend."
---

## Requirements

- Git
- A C++23 compiler: GCC 13.3 or newer, or Clang 19.1.1 or newer (the minimums Solidity 0.8.39 documents)
- CMake 3.21.3 or newer
- Boost 1.83 or newer, with `filesystem`, `program_options` and `unit_test_framework`
- [uv](https://docs.astral.sh/uv/) for the Python backend
- Disk: about 2.2 GB for the clone with its submodules, under 1 GB for a `Release` build tree, and about 0.3 GB for
  the backend's environment
- Memory: a compile job peaks at about 1.2 GB as `Release`, so give `-j` no more jobs than fit

A distribution's own packages can be older than this: Ubuntu 22.04 ships GCC 11.4 and Boost 1.74. The build
described here was made there with GCC 13.4 from the toolchain PPA and a Boost 1.83 built from source, passed as the
[Build](#build) section shows.

The tests need more than the build does: see [what the tests need](../contributing/testing.md#what-the-tests-need).

## Build

```bash
git clone https://github.com/algorandfoundation/puya-sol.git
cd puya-sol
git submodule update --init --recursive

cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j$(nproc)
ctest --test-dir build --output-on-failure

cd puya && uv sync && cd ..
```

`Release` is the build to use the compiler with: the binary is about 25 MB. `RelWithDebInfo` adds debug information for
working on the compiler itself, at a cost: its build tree is about 8 GB, the binary alone 710 MB.

If your default compiler is older than GCC 13, select it at configure time with
`CC=gcc-13 CXX=g++-13 cmake -S . -B build ...`. If Boost is installed outside the usual search paths, add
`-DBOOST_ROOT=/path/to/boost`. On macOS, see [macOS](#macos).

This produces:

- `build/puya-sol`, the Solidity-to-AWST frontend;
- `puya/.venv/bin/puya`, the AWST-to-TEAL backend ([Puya](https://github.com/algorandfoundation/puya), pinned in
  the `puya/` submodule).

The programs it compiles are AVM version 13, with no option for another: they run on a network at consensus version
v42 or later, the first with AVM 13. MainNet, TestNet and a current AlgoKit LocalNet are.

Next: [compile and deploy your first contract](first-contract.md).

## macOS

Solidity's own build requires AppleClang 17.0 or newer. The route tested is Homebrew's LLVM (Clang 23.1.5, on
macOS 15.1, arm64), with the backend pinned to Python 3.12 (`uv` otherwise picks the newest Python, for which
`pydantic-core` may not have wheels yet):

```bash
brew install cmake boost uv llvm
CC=$(brew --prefix llvm)/bin/clang CXX=$(brew --prefix llvm)/bin/clang++ CXXFLAGS="-include vector" \
  cmake -S . -B build -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build -j$(sysctl -n hw.ncpu)
cd puya && uv sync --python 3.12 && cd ..
```

`-include vector` works around a missing `#include <vector>` in the pinned Solidity sources
(`libyul/backends/evm/ssa/SSACFGTypes.h`), which newer libc++ no longer pulls in transitively; it was needed with
Homebrew Clang 23. Compiler flags given at configure time reach the Solidity build too.

Apple's own Clang builds it as well: tested with Apple clang 21.0 from the Command Line Tools (macOS 27.2, arm64) and
Homebrew's Boost 1.92: the `Release` commands under [Build](#build), with `-j$(sysctl -n hw.ncpu)` for
`-j$(nproc)`, no `-include vector`, and `uv sync --python 3.12` for the backend.

## Installing

```bash
cmake --install build --prefix /desired/prefix
```

installs the compiler with its bundled Solidity library ([`libs/AVM.sol`](../reference/avm-library.md)), which the build also stages under
`build/share/puya-sol/`, so a build directory outside the source tree works too.

## Pinned dependencies

The Solidity frontend and Puya are git submodules pinned to exact commits. CMake checks that `solidity` and its
nested submodules are clean and at the recorded commits, builds the Solidity libraries under `build/solidity/`
(never from the submodule's own build directory), and checks that Solidity's generated `BuildInfo.h` names the pinned
commit before linking. Any mismatch stops the build with an error.

Every build writes `build/puya-sol-build-manifest.txt` (target `puya-sol-build-manifest`): the repository and
submodule revisions, the toolchain and Boost versions, and SHA-256 hashes of the compiler and the bundled library.
