# Security

puya-sol is a compiler: a bug in it can turn correct Solidity into an AVM program that loses funds, bypasses access
control or reverts where it must not. It is pre-release and has not been audited.

## Reporting a vulnerability

> [!NOTE] 
> during the early access stage, our regular disclosure process is disabled. Instead, we encourage you to send your report directly to argimiro.delpozo@algorand.co for faster triaging and fixing. Thanks for your report!

## Supported versions

Fixes are made on `main`. There are no releases yet, so no older version is maintained.

## Deploying or reviewing a compiled contract

[Security considerations](docs/src/content/docs/reference/security-considerations.md) describes what a compiled
application accepts, which accounts hold which powers, what to verify on chain, and which differences from the EVM
change a security assumption.
