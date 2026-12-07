# Chainlink CCIP 2.0 (Ethereum mainnet: Router, OnRamp/OffRamp/FeeQuoter, verifiers, RMN, token pools)

Origin: `origin/chainwide-diff:ccip-chaindiff/{builds.json,src-avm,standins}`; `src-avm/` holds only the import closure of the
30 builds (three trees' `node_modules` were git-excluded on the branch and were copied from its checkout). Compiles every
distinct verified source once (`contract` names the deployed contract) plus the stand-ins StandInToken (the branch rewrote its
`NATIVE_SCALE` to 10**12 at build time; vendored as written) and ReplayActor, all with the xchain sender template and
`--storage-hash sha256`, unsplit. Re-entry family flags (ported to main, passed): `--reentrant-calls` (every
caller), `--delegate-routes` (Routers and the uros-split OnRamp/OffRamp/FeeQuoter/siloed pool), `--reuse-delegate-copies`
(Routers). `dropped_flags` per build: `--split-forward`,
`--outline F` (uros split), `--proxy-adaptation` (GHO pool), `--transient-boxes`.

License: the files marked `BUSL-1.1` are under the Business Source License of their CCIP version:
[`LICENSE-v1.5.md`](LICENSE-v1.5.md) (github.com/smartcontractkit/ccip), [`LICENSE-v1.6.md`](LICENSE-v1.6.md)
(github.com/smartcontractkit/chainlink, tag `contracts-ccip/v1.6.0-beta.0`) and [`LICENSE-v2.0.md`](LICENSE-v2.0.md)
(github.com/smartcontractkit/chainlink-ccip), each with its grants file; the other versions in the tree (ARMProxy 1.0,
Router 1.2, RMN 2.1) are under the same license with the parameters their version states upstream. The other files
are under the license their SPDX line names.
