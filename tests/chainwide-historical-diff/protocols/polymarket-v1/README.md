# Polymarket v1 (CTF exchange, Polygon)

Origin: `origin/chainwide-diff:polymarket-v1-chaindiff/{src-prepared,src-port}` (verified sources, pragmas relaxed by its
`prepare.py`; ConditionalTokens (solc 0.5.10) ported to 0.8 by its `port.py`, edits in `src-port/PORT.json`). The branch
had no build script; this recipe compiles CTFExchange, NegRiskCtfExchange, NegRiskAdapter and ConditionalTokens with the
EVM ABI, remappings from each tree's `_settings.json`. Flags dropped: none. `research_divergences` as the other projects.
