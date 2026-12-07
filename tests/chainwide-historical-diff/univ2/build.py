#!/usr/bin/env python3
"""build.py : both legs' programs from tests/chainwide-historical-diff/protocols/uniswap-v2 (the 0.8 port and the replay stand-ins).

  python3 build.py avm                        # puya-sol (PUYA_SOL_COMPILER, else build/puya-sol) -> out/avm/<Name>/
  <evm venv python> build.py evm              # solc 0.8.39 (chd_common.ORACLE_SOLC) via solcx -> out/evm/<Name>.json (abi, bytecode)

AVM: each build in tests/chainwide-historical-diff/protocols/uniswap-v2/builds.json with its flags and the research divergences the
chaindiff size corpus passes (tests/sizes/sizes.py RESEARCH_FLAGS). EVM: the port as verified (optimizer 999,999
runs, istanbul: no PUSH0 / MCOPY), the stand-ins at 200 runs, as the branch's evm_compile.py.
"""
from __future__ import annotations

import json
import pathlib
import sys

HERE = pathlib.Path(__file__).resolve().parent
REPO = HERE.parents[2]
PROJECT = REPO / "tests" / "chainwide-historical-diff" / "protocols" / "uniswap-v2"
sys.path.insert(0, str(HERE))
sys.path.append(str(HERE.parent))
from common import OUT  # noqa: E402
import lanes  # noqa: E402

EVM_UNITS = {   # name -> (tree, unit, runs)
    "UniswapV2Factory": ("src-port/UniswapV2Factory", "contracts/UniswapV2Factory.sol", 999_999),
    "UniswapV2Pair": ("src-port/UniswapV2Factory", "contracts/UniswapV2Pair.sol", 999_999),
    "UniswapV2Router01": ("src-port/UniswapV2Router01", "UniswapV2Router01.sol", 999_999),
    "UniswapV2Router02": ("src-port/UniswapV2Router02", "UniswapV2Router02.sol", 999_999),
    "StandInERC20": ("standins", "StandInERC20.sol", 200),
    "ReplayRouter": ("standins", "ReplayRouter.sol", 200),
}


def research_flags() -> list[str]:
    sys.path.insert(0, str(REPO / "tests" / "sizes"))
    import sizes
    return list(sizes.RESEARCH_FLAGS)


def build_avm() -> None:
    lanes.build_avm(OUT, ((b["name"], ["--source", str(PROJECT / b["main"]),
                                       *[x for p in b["import_paths"] for x in ("--import-path", str(PROJECT / p))],
                                       *[x for r in b["remappings"] for x in ("--remapping", r)],
                                       *b["flags"], *research_flags()])
                          for b in json.loads((PROJECT / "builds.json").read_text())["builds"]))


def build_evm() -> None:
    def unit(name, tree, path, runs):
        root = PROJECT / tree
        return (name, path, {str(p.relative_to(root)): {"content": p.read_text()} for p in root.rglob("*.sol")},
                {"optimizer": {"enabled": True, "runs": runs}, "evmVersion": "istanbul"},
                {"allow_paths": [str(root)], "base_path": str(root)})
    lanes.build_evm(OUT, (unit(name, *spec) for name, spec in EVM_UNITS.items()))


if __name__ == "__main__":
    {"avm": build_avm, "evm": build_evm}[sys.argv[1]]()
