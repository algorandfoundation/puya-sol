# Circle CCTP V1 + V2 (Ethereum mainnet)

Origin: `origin/chainwide-diff:cctp-chaindiff/{work,standins}` (verified sources patched by its `prepare.py`). Compiles
v1 MessageTransmitter/TokenMessenger/TokenMinter, v2 MessageTransmitterV2/TokenMessengerV2/TokenMinterV2 (implementations)
and StandInMintBurnToken, with the chainwide xchain sender template (`avm_leg.xchain_compile_args`).
Flags dropped: `--evm-storage-layout` (removed; slot layout is the default). The branch passed every tree file as a
`--source`; here only the main file (imports resolve through the tree). `research_divergences` as the branch.
