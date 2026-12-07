# Uniswap V2 (Ethereum mainnet)

Origin: `origin/chainwide-diff:uniswap-v2-chaindiff/{src-port,standins}` (verified sources after its `port.py`; edits in
`src-port/PORT.json`). Compiles UniswapV2Factory (pairs as `--child-programs-via-box` children), UniswapV2Router01/02 and the
replay stand-ins StandInERC20 and ReplayRouter (`--delegatable`).
Re-entry family flags (ported to main, passed): `--reentrant-calls` (all), plus `--delegate-routes
--reuse-delegate-copies` (ReplayRouter). Flags dropped: `--transient-boxes` (ReplayRouter; superseded by box transient storage). `research_divergences`: the branch passed every `framework.compile._RESEARCH_DIVERGENCES`.
