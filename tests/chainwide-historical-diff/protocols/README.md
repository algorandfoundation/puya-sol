# Protocol builds

Compile inputs of multi-contract mainnet protocols, for compile testing and the `chaindiff` size table
(no transactions yet). One directory per project: `builds.json` lists the builds
(`{name, main, import_paths, remappings, flags}`, paths relative to the project directory; `research_divergences: true` adds
every `framework.compile._RESEARCH_DIVERGENCES`). The re-entry family (`--reentrant-calls`,
`--delegate-routes`, `--reuse-delegate-copies`) is in `flags`; `dropped_flags` and each README
name the flags left out. Each project README records where its sources came from. The SP1 verifiers are the
tracked `../cases/zk_sp1_*` cases instead.
