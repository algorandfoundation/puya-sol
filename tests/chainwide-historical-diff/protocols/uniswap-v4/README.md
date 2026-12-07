# Uniswap V4 (Ethereum mainnet)

Origin: `origin/chainwide-diff:uniswap-v4-chaindiff/{src-prepared,standins}` (verified sources prepared by its scripts; only the
four compiled trees are vendored). Compiles PoolManager, PositionManager, FewETHHook, UniversalRouter (all `--delegatable`) and
the stand-ins StandInERC20/StandInPermit2/StandInWETH9/ReplayRouter, unsplit (the branch uros-split the large ones).
Re-entry family flags (ported to main, passed): `--delegate-routes --reuse-delegate-copies --reentrant-calls`.
Flags dropped: `--transient-boxes` (superseded by box-backed transient storage on main), `--mod-wraps` (optional, env-gated).

License: the files marked `BUSL-1.1` (v4-core) are under the Business Source License in [`LICENSE`](LICENSE) (from
github.com/Uniswap/v4-core, `licenses/BUSL_LICENSE`); the other files are under the license their SPDX line names.
