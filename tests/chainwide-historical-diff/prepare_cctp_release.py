#!/usr/bin/env python3
"""Prepare current V2 sources on the cached historical inputs in a fresh directory.

The source checkout must include its pinned memview-sol and OpenZeppelin
dependencies. This is a current-code compatibility replay, not an assertion
that the release was deployed during the historical input window.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import re
import shutil
import subprocess
from pathlib import Path

from build_v2_avm import TAGS
from chd_common import relax_pragma

HERE = Path(__file__).parent
REMAPPINGS = {
    "@memview-sol/": "lib/memview-sol/",
    "@openzeppelin/": "lib/openzeppelin-contracts/",
}


def source_closure(root: Path, main: str) -> dict[str, str]:
    sources: dict[str, str] = {}

    def visit(relative: str) -> None:
        if relative in sources:
            return
        text = sources[relative] = (root / relative).read_text()
        for imported in re.findall(
            r'import\s+(?:[^;]*?\sfrom\s*)?[\'"]([^\'"]+)[\'"]\s*;', text
        ):
            for prefix, target in REMAPPINGS.items():
                if imported.startswith(prefix):
                    path = root / (target + imported[len(prefix) :])
                    break
            else:
                path = root / Path(relative).parent / imported
            visit(path.resolve().relative_to(root.resolve()).as_posix())

    visit(main)
    return sources


def prepare(source: Path, cases: Path, output: Path, solc: Path, revision: str) -> None:
    output.mkdir(parents=True, exist_ok=False)
    destination = output / "cases"
    provenance = {"revision": revision, "source_tree": str(source), "contracts": {}}
    for tag in [*TAGS, "cctp_minter"]:
        shutil.copytree(
            cases / tag,
            destination / tag,
            ignore=lambda _path, names: [
                n
                for n in names
                if n.startswith(("out", "report", "avm_results"))
                or n in {".git", ".compile_cache", "__pycache__"}
            ],
        )
    for tag, contract in TAGS.items():
        case_dir = destination / tag
        main = f"src/v2/{contract}.sol"
        sources = source_closure(source, main)
        settings = {
            "remappings": [k + "=" + v for k, v in REMAPPINGS.items()],
            "outputSelection": {"*": {"*": ["abi"]}},
        }
        unit = {
            "language": "Solidity",
            "sources": {name: {"content": text} for name, text in sources.items()},
            "settings": settings,
        }
        compiled = subprocess.run(
            [str(solc), "--standard-json"],
            input=json.dumps(unit),
            text=True,
            capture_output=True,
            check=True,
            timeout=120,
        )
        result = json.loads(compiled.stdout)
        errors = [
            e["formattedMessage"]
            for e in result.get("errors", [])
            if e["severity"] == "error"
        ]
        if errors:
            raise RuntimeError("\n".join(errors))
        shutil.rmtree(case_dir / "src")
        records = []
        for name, text in sorted(sources.items()):
            prepared = relax_pragma(text, pre08=True)
            path = case_dir / "src" / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(prepared)
            records.append(
                {
                    "path": name,
                    "original_sha256": hashlib.sha256(text.encode()).hexdigest(),
                    "prepared_sha256": hashlib.sha256(prepared.encode()).hexdigest(),
                }
            )
        case = json.loads((case_dir / "case.json").read_text())
        case["abi"] = result["contracts"][main][contract]["abi"]
        case["multifile"] = {
            "main": main,
            "files": sorted(set(sources) - {main}),
            "remappings": settings["remappings"],
        }
        case["coverage_source"] = {
            "revision": revision,
            "scope": "current implementation on historical inputs; not original deployment-era code",
        }
        (case_dir / "case.json").write_text(json.dumps(case, indent=2) + "\n")
        provenance["contracts"][tag] = records
    config = json.loads((HERE / "joint_config_v2.json").read_text())
    for call in config["init_calls"]:
        if call["tag"] == "cctp2_messenger":
            old = call["args"]
            call["sig"] = (
                "initialize((address,address,address,address,address,address),uint256,uint32[],bytes32[])"
            )
            # Zero minimum fee preserves the old window's fee policy. The
            # separate current-V2 scenario suite exercises nonzero fees.
            call["args"] = [old[:5] + [old[0]], 0, *old[5:]]
    (output / "joint_config.json").write_text(json.dumps(config, indent=2) + "\n")
    (output / "source-provenance.json").write_text(
        json.dumps(provenance, indent=2) + "\n"
    )


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument(
        "output", type=Path, help="new directory; existing directories are refused"
    )
    parser.add_argument("--cases", type=Path, default=HERE / "cases")
    parser.add_argument("--solc", type=Path, required=True)
    parser.add_argument(
        "--revision", required=True, help="upstream commit recorded in the provenance"
    )
    args = parser.parse_args()
    prepare(
        args.source.resolve(),
        args.cases.resolve(),
        args.output.resolve(),
        args.solc.resolve(),
        args.revision,
    )
