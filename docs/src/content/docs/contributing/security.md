---
title: "Security"
description: "How to report a vulnerability in puya-sol privately, and what is in scope."
---

puya-sol is a compiler: a bug in it can turn correct Solidity into an AVM program that loses funds, bypasses access
control or reverts where it must not. Please report such problems privately. What a compiled application accepts and
what a deployer or an auditor verifies is on [Security considerations](../reference/security-considerations.md).

## Reporting a vulnerability

- Use GitHub's private vulnerability reporting: the repository's **Security** tab, then **Report a vulnerability**.
  Do not open a public issue, pull request or discussion for it.
- Include:
  - the smallest Solidity source that shows the problem, and the exact `puya-sol` command line (flags matter);
  - the compiler commit (`git rev-parse HEAD`, or `build/puya-sol-build-manifest.txt`);
  - what the EVM does (solc version and pipeline, legacy or via-IR) and what the compiled AVM program does;
  - the impact you see: who can exploit it and what they gain.
- Please give a reasonable time to fix before any disclosure; the maintainers will coordinate a disclosure date with
  you.

## In scope

- Miscompilation: an AVM program whose behaviour differs from the Solidity source in a way not listed under
  [EVM divergences](../evm/index.md).
- A documented divergence that is broader than its documentation, or a missing compile error for behaviour the
  documentation says is rejected.
- Authentication flaws in compiler-generated protocols: deferred construction (`__postInit`), child-program
  provisioning, the runtime-program installation of `--creation-runtime-separation`, delegate copies and their
  envelopes, linked library calls (`--link-library`), re-entry frames.
- The flag marked experimental (`--reentrant-calls`); it is not meant for deployments.
- The bundled `libs/AVM.sol` library.

## Out of scope

- Behaviour documented as an EVM divergence, used as documented.
- Bugs in solc or Puya themselves (report those upstream), unless puya-sol relies on them unsafely.
- The test harness, size tooling and replay lanes under `tests/`.
