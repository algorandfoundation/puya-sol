# Notice: solc's semantic tests

Most contracts under `tests/<category>/contracts/` are copies of the semantic tests of the Solidity compiler
(`test/libsolidity/semanticTests` of <https://github.com/argotorg/solidity>), which are under the GNU General Public
License version 3 ([`LICENSE`](../../LICENSE)). The categories `puyasolRegression` and `avmStdlib` hold the project's
own tests.

[`UPSTREAM.txt`](UPSTREAM.txt) compares every contract of the other categories with solc's tests at the commit the
`solidity` submodule pins:

- `identical`: a byte-for-byte copy of the upstream file it names.
- `modified`: a copy of the upstream file it names, modified by the puya-sol project since 2026-03-17 to compile and
  run on the AVM.
- `not-upstream`: no upstream file has that content or that name: a test of the project's own (its SPDX line or a
  `CUSTOM (puya-sol)` header says so), or a copy of a test that solc has since removed or renamed.

The Python tests (`test_*.py`) that drive these contracts are the project's own; their expected values come from the
`// ----` sections of solc's tests. After adding, changing or removing a contract here, regenerate the list:
`python3 -m framework.upstream_notice --write` (the framework's unit tests check that it is current).
