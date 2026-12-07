#!/usr/bin/env python3
"""Recompile the CCTP v1 joint-lane artifacts with the CURRENT compiler.

  python3 refresh_cctp_artifacts.py [tag ...] [--cases DIR]
                                    (default tags: cctp_transmitter cctp_messenger cctp_minter)

Writes cases/<tag>/out_avm_joint/<Contract>.{approval,clear}.{teal,bin} and
<Contract>.arc56.json through the semantic-test framework's compile path
(build/puya-sol → puya with the research
allow-divergence list), in the EVM profile with the xchain sender template —
the same flags as the chaindiff CCTP builds and the per-contract lane: the joint
oracle lane (oracle_cctp_historical.py) sends every historical call as EVM
calldata (keccak selector + EVM ABI body), and CCTP's `Message` library needs
160-bit addresses (`uint160(addr)`, `abi.encodePacked(address)`), which the ARC4
profile's account-wide addresses reject. The separate out_avm_joint directory is
never overwritten by a per-contract replay's out_avm compilation. Storage is
solc's slot layout, so the joint storage comparison is slot-for-slot against
the EVM leg's traced SSTOREs.

For cctp_minter the StubERC20 dependency (deps/argdep_<usdc>/prepared.sol) is
recompiled too: both joint configs deploy the stub from that out_avm_joint.

Compile only — nothing is deployed and LocalNet is not contacted.  Multi-file
(v2) cases are refused: build_v2_avm.py owns those (source patches P1/P2 and
per-method --ensure-budget).  Every artifact is validated afterwards with the
driver's own check (`oracle_cctp_historical.py --check-artifacts`), so a
compile that silently came out in the wrong profile or storage model fails
here, not in the middle of a replay.
"""

from __future__ import annotations

import argparse
import os
import runpy
import sys
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(HERE.parents[0] / "solidity-semantic-tests"))

from avm_leg import xchain_compile_args, xchain_template_bytes  # noqa: E402
from chd_common import CASES, load_json  # noqa: E402
from oracle_cctp_historical import JOINT_ARTIFACT_DIR  # noqa: E402

DEFAULT_TAGS = ("cctp_transmitter", "cctp_messenger", "cctp_minter")
# Flags on top of the framework's defaults: the EVM profile and the xchain
# template the per-contract lane compiles with (unclaimed historical senders
# keep their 20-byte addresses: msg.sender is txn Sender's low 160 bits).
JOINT_LANE_ARGS = ["--contract-abi", "evm", *xchain_compile_args(xchain_template_bytes())]
# Signature verification (ecdsa_pk_recover per attester) exceeds a pooled group's
# budget: these entry points OpUp to the historical 45000 (CCTP_ENSURE_BUDGET).
ENSURE_BUDGET = {
    "cctp_transmitter": ["receiveMessage:{budget}", "replaceMessage:{budget}"],
}


def ensure_budget_args(tag: str) -> tuple[str, ...]:
    """The --ensure-budget flags the joint lane compiles `tag` with (none for most cases)."""
    budget = os.environ.get("CCTP_ENSURE_BUDGET", "45000")
    return tuple(arg for spec in ENSURE_BUDGET.get(tag, [])
                 for arg in ("--ensure-budget", spec.format(budget=budget)))


def compile_into(out_dir: Path, source: Path, label: str, extra: tuple[str, ...] = ()) -> list[str]:
    """Compile one single-file source into out_dir; returns contract names."""
    from framework import Harness

    # MessageTransmitter is a 16 KB O2 program; the framework's 120 s default
    # is sized for the semantic suite.
    os.environ.setdefault("PUYA_SOL_COMPILE_TIMEOUT", "900")
    # Harness only uses its LocalNet handle to deploy; compile never touches it.
    harness = Harness(None, out_dir)
    started = time.time()
    artifacts = harness.compile(source, extra_args=list(JOINT_LANE_ARGS) + list(extra))
    names = sorted(artifacts.by_contract)
    print(
        f"[refresh] {label}: compiled {names} in {time.time() - started:.0f}s "
        f"({' '.join(JOINT_LANE_ARGS)}) -> {out_dir}",
        flush=True,
    )
    return names


# The v1 sources are Solidity 0.7.6 compiled with the pragma relaxed to 0.8, so
# arithmetic that 0.7 wraps must be marked unchecked to keep its meaning.  Each
# entry must match exactly once in a source that contains its anchor.
PRE08_SOURCE_PATCHES = (
    # TypedMemView.index: uint8(32 * 8) wraps to 0 under 0.7.
    ("        uint8 bitLength = _bytes * 8;\n",
     "        uint8 bitLength;\n        unchecked { bitLength = _bytes * 8; }\n"),
)


def pre08_source(source: Path, out_dir: Path) -> Path:
    """`source` with PRE08_SOURCE_PATCHES applied, written into out_dir."""
    text = source.read_text()
    for old, new in PRE08_SOURCE_PATCHES:
        count = text.count(old)
        if count > 1:
            sys.exit(f"[refresh] {source}: pre-0.8 patch site matched {count} times: {old.strip()}")
        text = text.replace(old, new)
    out_dir.mkdir(parents=True, exist_ok=True)
    patched = out_dir / "prepared.pre08.sol"
    patched.write_text(text)
    return patched


def compile_case(tag: str, source: Path, out_dir: Path) -> list[str]:
    """Compile a single-file source as the joint lane compiles case `tag`: the pre-0.8 patches, the lane's
    flags and the case's --ensure-budget entry points. Upgrade eras (gen_upgrades.py) compile the same way."""
    return compile_into(out_dir, pre08_source(source, out_dir), tag, ensure_budget_args(tag))


def refresh(tag: str, cases: Path, driver: dict) -> None:
    case_dir = cases / tag
    case = load_json(case_dir / "case.json")
    if case.get("multifile"):
        sys.exit(
            f"[refresh] {tag} is a multi-file (v2) case; build it with "
            f"`python3 build_v2_avm.py {cases}` instead"
        )
    out_dir = case_dir / JOINT_ARTIFACT_DIR
    stub_tag = driver["STUB_SOURCE"]["tag"]
    if tag == stub_tag:
        # The stub first, so the main contract's awst.json/options.json/log
        # are the ones left at the top level of out_avm_joint.
        stub_dir = case_dir / "deps" / f"argdep_{driver['STUB_CONFIG']['address'][2:10]}"
        stub_source = stub_dir / "prepared.sol"
        if not stub_source.exists():
            sys.exit(f"[refresh] {tag}: StubERC20 source missing at {stub_source}")
        compile_into(out_dir, stub_source, f"{tag} StubERC20 dependency")
    compile_case(tag, case_dir / "prepared.sol", out_dir)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("tags", nargs="*", default=list(DEFAULT_TAGS))
    parser.add_argument("--cases", type=Path, default=CASES)
    args = parser.parse_args(argv)
    cases = args.cases.resolve()
    driver = runpy.run_path(str(HERE / "oracle_cctp_historical.py"))
    for tag in args.tags:
        refresh(tag, cases, driver)
    try:
        checked = driver["validate_joint_artifacts"](cases, tags=set(args.tags))
    except driver["ArtifactError"] as error:
        print(f"[refresh] artifact check FAILED: {error}", file=sys.stderr)
        return 1
    for label, info in checked.items():
        print(
            f"[refresh] artifact ok: {label}: {info['methods']} EVM selectors, "
            f"{info['signatures_checked']} signature(s) resolve, "
            f"{info['storage_model']}, {info['approval_bytes']} B approval"
        )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
