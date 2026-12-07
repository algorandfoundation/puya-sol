# Folks Finance xChain (hub on Avalanche C-Chain, spokes, bridge adapters)

Origin: github.com/Folks-Finance/xchain-contracts @7f631fe (Business Source License 1.1, `LICENSE.md`), not vendored on the
branch: `src-prepared/` (its `prepare.py`: pragmas relaxed, `pragmas.json`) copied from the branch checkout, only the import
closure of the 27 builds. Compiles every deployable contract with `--contract-abi evm --evm-chain-id 43114`; LoanManager,
HubNonBridgedTokenPool, HubCircleTokenPool, HubRewardsV2, RewardsV1 at `--optimization-level 1` (puya -O2 crash), unsplit.
Re-entry family flags (ported to main, passed; the three uros-split pools): `--delegate-routes --reentrant-calls`. Dropped: `--split-forward`.
LoanManager, HubRewardsV2 and RewardsV1 link the five logic libraries (`--delegatable --link-library LiquidationLogic
LoanManagerLogic LoanPoolLogic RewardLogic UserLoanLogic`): HubRewardsV2's and RewardsV1's LoanManager fit 16 KiB that way
(23,601 -> 14,741 B, libraries at most 13,493 B); the LoanManager build's LoanManagerLogic library is still 17,109 B.
