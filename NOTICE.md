# Notices

puya-sol, a Solidity compiler for the Algorand Virtual Machine.

Copyright (C) 2026 Algorand Foundation

## License

puya-sol is free software: you can redistribute it and/or modify it under the terms of the GNU General Public License
as published by the Free Software Foundation, either version 3 of the License, or (at your option) any later version.

puya-sol is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied
warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for more details.

You should have received a copy of the GNU General Public License along with puya-sol, in [`LICENSE`](LICENSE). If
not, see <https://www.gnu.org/licenses/>.

Within this repository:

- `src/libs/` (`AVM.sol`, the library contracts import and compile into their own programs) is under the MIT License
  ([`LICENSES/MIT.txt`](LICENSES/MIT.txt)), as its SPDX line says.
- `examples/` (the contracts and scripts the documentation walks through) is under the MIT License too, as the SPDX
  line of each file says.
- Test contracts the project wrote carry their own SPDX line (most say MIT).
- Third-party files keep their own licenses: see the last two sections.

## Exception for compiled output

Additional permission under section 7 of the GNU General Public License, version 3:

The output of puya-sol is not covered by the GNU General Public License. Its output is what it writes when it
compiles source code: the TEAL and bytecode programs, the application specifications (ARC-32, ARC-56), source maps,
the AWST and its other output files. You may use, copy, modify and distribute that output under terms of your choice,
including the parts of puya-sol that are copied into it (such as the routines its code generation emits into
programs).

This permission does not apply to puya-sol itself or to a modified version of it. It covers only the code of the
copyright holders named in this file and grants nothing on behalf of the authors of the software puya-sol links or
runs (next section). If you modify puya-sol, you may extend this permission to your version, but you are not obliged
to do so; if you do not, delete it from your version.

## Third-party software

- **The Solidity compiler (solc)**, under the GNU General Public License version 3 (`solidity/LICENSE.txt`). puya-sol
  is built on solc's front end: the build compiles and statically links solc's libraries from the `solidity`
  submodule (<https://github.com/argotorg/solidity>, at the commit the submodule pins). The puya-sol program is
  therefore a combined work under the GNU General Public License version 3, and whoever distributes it must offer the
  corresponding source of both, the submodule included.
- **Puya**, under the GNU Affero General Public License version 3 (`puya/LICENSE`,
  <https://github.com/algorandfoundation/puya>). puya-sol runs Puya as a separate program and does not link it. The
  terms of what Puya writes are Puya's.

## Third-party sources in the tests

The tests contain third-party source code, used only to test the compiler.

- `tests/solidity-semantic-tests/`: copies of solc's semantic tests, under the GNU General Public License version 3;
  [its notice](tests/solidity-semantic-tests/NOTICE.md) lists which are copied and which are modified.
- `tests/chainwide-historical-diff/` (`protocols/`, `cases/`) and `tests/solar/`: verified sources of deployed
  protocols and of the libraries they import. Each file is under the license its SPDX line names, or its project's
  license. Where an upstream license asks for its text to go with every copy, the text is in that project's directory
  (Folks Finance, Aave v4, Chainlink CCIP, Polymarket CTF Exchange V2, Uniswap v3 core, Uniswap v4 core, Solady), and
  the project's README names where the sources come from. The files under a Business Source License are here only for
  testing, a non-production use those licenses grant.
- `@zk-kit/lean-imt.sol` under `tests/chainwide-historical-diff/cases/zk_privacypools_entry/` is published under the
  MIT License; its `Constants.sol` carries an `UNLICENSED` SPDX line.
- [`LICENSES/`](LICENSES/) holds the texts of the other licenses that SPDX lines in this repository name: GPL-2.0,
  LGPL-3.0, AGPL-3.0, Apache-2.0, MIT, CC0-1.0 and the Unlicense. GPL-3.0 is [`LICENSE`](LICENSE).
