# Security

puya-sol is a compiler: a bug in it can turn correct Solidity into an AVM program that loses funds, bypasses access
control or reverts where it must not. It is pre-release and has not been audited.

## Reporting a vulnerability

Report it privately through GitHub: the repository's **Security** tab, then **Report a vulnerability**. Do not open
a public issue, pull request or discussion for it.

[The security page](docs/src/content/docs/contributing/security.md) says what to include in a report, what is in
scope and how a disclosure date is agreed.

## Supported versions

Fixes are made on `main`. There are no releases yet, so no older version is maintained.

## Deploying or reviewing a compiled contract

[Security considerations](docs/src/content/docs/reference/security-considerations.md) describes what a compiled
application accepts, which accounts hold which powers, what to verify on chain, and which differences from the EVM
change a security assumption.
