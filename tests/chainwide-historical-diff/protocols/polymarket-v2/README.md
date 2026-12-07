# Polymarket v2 (CTF exchange v2, Polygon)

Origin: `origin/chainwide-diff:polymarket-v2-chaindiff/src-prepared` (verified sources, pragmas relaxed by its `prepare.py`;
per-file edits in `src-prepared/PREPARED.json`). Compiles CTFExchange, NegRiskCtfExchange (same source), CtfCollateralAdapter,
NegRiskCtfCollateralAdapter and CollateralToken (the last three `--delegatable`: UUPS `upgradeToAndCall`).
Flags dropped: none. `research_divergences`: the branch passed every `framework.compile._RESEARCH_DIVERGENCES`.

License: the files marked `BUSL-1.1` are under the Business Source License in [`LICENSE.md`](LICENSE.md)
(from github.com/Polymarket/ctf-exchange-v2); the other files are under the license their SPDX line names.
