#!/usr/bin/env python3
"""build.py : both legs' programs: the CTF's 0.8 port (cases/cd_pm_ctf/prepared.sol, the per-contract case's source)
and the collateral stand-in.

  python3 build.py avm                        # puya-sol (PUYA_SOL_COMPILER, else build/puya-sol) -> OUT/avm/<Name>/
  <evm venv python> build.py evm              # solc 0.8.39 (chd_common.ORACLE_SOLC) via solcx -> OUT/evm/<Name>.json (abi, bytecode)

AVM: the per-contract oracle lane's flags for this case (--contract-abi evm, --codegen legacy: the CTF was verified
without viaIR) and no xchain template (msg.sender of an unclaimed account is its low 20 bytes). EVM: the pre-0.8
case convention (solc 0.8.39, the version puya-sol is built on, on the port), the verified optimizer settings (200 runs) and EVM version (petersburg).
"""
from __future__ import annotations

import pathlib
import sys

HERE = pathlib.Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
sys.path.append(str(HERE.parent))
from common import CTF_SOURCE, OUT, STANDIN_SOURCE  # noqa: E402
import lanes  # noqa: E402

UNITS = {   # name -> (source, solc settings)
    "ConditionalTokens": (CTF_SOURCE, {"optimizer": {"enabled": True, "runs": 200}, "evmVersion": "petersburg"}),
    "CollateralStandIn": (STANDIN_SOURCE, {"optimizer": {"enabled": True, "runs": 200}, "evmVersion": "petersburg"}),
}
AVM_FLAGS = ["--contract-abi", "evm", "--codegen", "legacy"]


def build_avm() -> None:
    lanes.build_avm(OUT, ((name, ["--source", str(source), "--import-path", str(source.parent), *AVM_FLAGS])
                          for name, (source, _settings) in UNITS.items()))


def build_evm() -> None:
    lanes.build_evm(OUT, ((name, source.name, {source.name: {"content": source.read_text()}}, settings, {})
                          for name, (source, settings) in UNITS.items()))


if __name__ == "__main__":
    {"avm": build_avm, "evm": build_evm}[sys.argv[1]]()
