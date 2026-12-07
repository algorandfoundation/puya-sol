# Uniswap V3 (Ethereum mainnet)

Origin: `origin/chainwide-diff:uniswap-v3-chaindiff/{src-port,standins}` (identical to `uniswap-v3-bench`; one copy). Compiles
UniswapV3Pool, UniswapV3Factory, SwapRouter, NonfungiblePositionManager, SwapRouter02 and the stand-ins StandInERC20 and
ReplayRouter, unsplit. Re-entry family flags (ported to main, passed): `--reentrant-calls` (pool, stand-in), plus `--delegate-routes
--reuse-delegate-copies` (routers, position manager). The pool's constructor reads its parameters from its deployer, as
upstream (`IUniswapV3PoolDeployer(msg.sender).parameters()`), so the factory is built `--delegatable --reentrant-calls`:
the constructor's call runs in the factory's frame. The deployer's `new UniswapV3Pool{salt: ...}()` is the one edit
left there: the AVM has no salted creation. Flags dropped: `--split-child UniswapV3Pool`, `--split-calls` (uros split;
the factory uses main's `--child-programs-via-box` for its pool child instead), `--transient-boxes`, optional `--mod-wraps`.

License: the files marked `BUSL-1.1` (v3-core) are under the Business Source License in [`LICENSE`](LICENSE) (from
github.com/Uniswap/v3-core), whose change date, 2023-04-01, has passed: they are now under GPL-2.0-or-later. The other
files are under the license their SPDX line names.
