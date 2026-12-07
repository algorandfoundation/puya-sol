# Aave V4 (Ethereum mainnet: hub, spokes, configurators, oracle, position managers, gateways)

Origin: `origin/chainwide-diff:aave-v4-chaindiff/aave-uros/src-patched` (verified sources, pragmas relaxed, plus the branch's
AVM-only patches, the LiquidationTwin and the stand-ins). Compiles the 18 targets of its `aave-uros/build.py`, unsplit, with
`--contract-abi evm --evm-chain-id 1` and the xchain sender template (version 9). The branch's ARC-4 profile with
`--evm-selectors` is not used: this compiler accepts `--xchain-template` only with `--contract-abi evm`.
Flags dropped (removed from the compiler): `--legacy-source-rewrite`, `--canonical-app-identity`, `--native-unit-scale
1000000000000`, `--evm-storage-layout`, and the divergence name `self-call`; the rest of its divergences are the research set.
SpokeInstance and LiquidationTwin are built with `--delegatable --link-library LiquidationLogic`: the public library reaches
OpenZeppelin's `SafeERC20`, whose assembly builds its call in memory, and assembly that touches memory is refused in an
unlinked public library call (see "Assembly that touches memory inside a public library call" in the inline-Yul boundary
page).

License: the files marked `LicenseRef-BUSL` are under Aave Labs' Business Source License, [`LICENSE.md`](LICENSE.md)
(from github.com/aave/aave-v4); the other files are under the license their SPDX line names.
