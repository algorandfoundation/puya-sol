#!/usr/bin/env python3
"""Build the CCTP v2 out_avm_joint artifacts (EVM profile + xchain template, slot storage).

  python3 build_v2_avm.py [cases-dir]

Patches (applied to a DISPOSABLE tree copy; the fetched corpus is immutable,
each application is printed and must hit or the build aborts):
  P1 Denylistable.notDenylistedCallers: the `msg.sender != tx.origin` branch
     is deleted — tx.origin has no distinct AVM meaning; origin == sender for
     every replayed root call (also true on the spoofed EVM leg), so the
     branch is unreachable and sender-only denylisting is exact.
  P2 `_disableInitializers();` in implementation constructors is neutralized —
     the replay deploys implementations DIRECTLY (no proxy hop) and then
     replays the proxy's historical initialize() calldata, which the
     UUPS-safety latch would otherwise reject.
  P0 the pre-0.8 arithmetic 0.7 wraps (refresh_cctp_artifacts.PRE08_SOURCE_PATCHES,
     TypedMemView.index's uint8(32 * 8)) is marked unchecked: the sources are
     0.7.6 compiled with 0.8 semantics; each site must match exactly once.
  P3 (explicit --address-config only): map known Ethereum contract addresses
     to the configured application IDs after parsing a signed message. The
     signed bytes themselves are unchanged. Unknown addresses stay unchanged.
"""

from __future__ import annotations

import argparse
import json
import os
import shlex
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

from oracle_cctp_historical import JOINT_ARTIFACT_DIR

HERE = Path(__file__).parent
ROOT = HERE.parent.parent
PUYA_SOL = Path(os.environ.get("PUYA_SOL_COMPILER", ROOT / "build" / "puya-sol"))
PUYA = ROOT / "puya" / ".venv" / "bin" / "puya"

# The compiler is fail-closed on EVM behaviours the AVM cannot reproduce
# (address.balance in microAlgos, an uncatchable low-level call failure, ...)
# and MessageTransmitterV2 uses two of them.  This research harness
# acknowledges the same list the semantic-test framework passes for every
# per-contract replay (framework/compile.py::_RESEARCH_DIVERGENCES), so the v2
# artifacts carry exactly the divergences the v1 ones do.
sys.path.insert(0, str(ROOT / "tests" / "solidity-semantic-tests"))
from framework.compile import _RESEARCH_DIVERGENCES as RESEARCH_DIVERGENCES  # noqa: E402
from refresh_cctp_artifacts import JOINT_LANE_ARGS, PRE08_SOURCE_PATCHES  # noqa: E402

TAGS = {
    "cctp2_transmitter": "MessageTransmitterV2",
    "cctp2_messenger": "TokenMessengerV2",
    "cctp2_minter": "TokenMinterV2",
}

# v2's message parsing is heavier than v1's and a 16-txn group's pooled
# budget (16 x 700) is the protocol ceiling, so the hot entry points request
# their own budget via OpUp — what a real deployment does.
ENSURE_BUDGET = {
    "cctp2_transmitter": ["receiveMessage:45000", "sendMessage:20000"],
    # v2's handlers are handleReceive(Un)FinalizedMessage; the old
    # handleReceiveMessage entry matched nothing and was silently ignored.
    "cctp2_messenger": [
        "depositForBurn:20000",
        "depositForBurnWithHook:20000",
    ],
    "cctp2_minter": ["mint:20000", "burn:20000"],
}

P1_MARK = "if (msg.sender != tx.origin) {"
P2_MARK = "_disableInitializers();"


def apply_patches(tree: Path, tag: str, address_map: dict[str, int] | None = None) -> list[str]:
    applied = []
    for path in sorted(tree.rglob("*.sol")):
        text = path.read_text()
        changed = text
        for old, new in PRE08_SOURCE_PATCHES:
            count = changed.count(old)
            if count > 1:
                raise ValueError(f"{path}: pre-0.8 patch site matched {count} times: {old.strip()}")
            if count:
                changed = changed.replace(old, new)
                applied.append(f"P0 pre-0.8 wrap kept unchecked: {path.name}")
        if P1_MARK in changed:
            lines = changed.splitlines(keepends=True)
            out, i = [], 0
            while i < len(lines):
                if P1_MARK in lines[i]:
                    depth = lines[i].count("{") - lines[i].count("}")
                    out.append(
                        "        // v2 replay patch P1: tx.origin == msg.sender on "
                        "AVM; origin-differs branch unreachable\n"
                    )
                    i += 1
                    while i < len(lines) and depth > 0:
                        depth += lines[i].count("{") - lines[i].count("}")
                        i += 1
                    applied.append(f"P1 tx.origin branch removed: {path.name}")
                    continue
                out.append(lines[i])
                i += 1
            changed = "".join(out)
        if P2_MARK in changed:
            changed = changed.replace(
                P2_MARK,
                "// v2 replay patch P2: initializers stay enabled for the "
                "direct-deploy + historical-initialize replay",
            )
            applied.append(f"P2 _disableInitializers neutralized: {path.name}")
        # Signed messages retain their exact bytes for ecrecover. Translate
        # only known contract addresses when the message parser materializes
        # an address value; never truncate arbitrary Ethereum addresses.
        if address_map and path.name == "AddressUtils.sol":
            marker = "return address(uint160(uint256(_buf)));"
            if changed.count(marker) != 1:
                raise ValueError(f"{path}: expected one AddressUtils.toAddress return")
            mapping = "\n        ".join(
                f'if (_replayAddress == hex"{bytes(12).hex() + bytes.fromhex(address[2:]).hex()}") '
                f"return address(uint160({app_id}));"
                for address, app_id in sorted(address_map.items())
            )
            # Solidity's conversion discards the high 96 bits. Match the
            # same low 160-bit value, including noncanonical message padding.
            mask = "bytes32 _replayAddress = bytes32(uint256(uint160(uint256(_buf))));"
            changed = changed.replace(marker, mask + "\n        " + mapping + "\n        " + marker)
            applied.append(f"P3 known contract address mapping: {path.name}")
        if changed != text:
            path.write_text(changed)
    return applied


def build(cases: Path, tag: str, contract: str, address_map: dict[str, int] | None = None) -> None:
    case_dir = cases / tag
    mf = json.loads((case_dir / "case.json").read_text())["multifile"]
    with tempfile.TemporaryDirectory(prefix=f"v2avm-{tag}-") as tmp:
        tree = Path(tmp) / "src"
        shutil.copytree(case_dir / "src", tree)
        applied = apply_patches(tree, tag, address_map)
        for line in applied:
            print(f"[{tag}] {line}")
        if tag == "cctp2_messenger" and not any("P1" in a for a in applied):
            sys.exit(f"[{tag}] expected the tx.origin patch to apply")
        # TokenMinterV2 is deployed directly on mainnet (no proxy, no
        # Initializable latch) — P2 applies only to the proxied contracts.
        if not any("P0" in a for a in applied):
            sys.exit(f"[{tag}] expected the pre-0.8 TypedMemView patch to apply")
        if tag != "cctp2_minter" and not any("P2" in a for a in applied):
            sys.exit(f"[{tag}] expected the _disableInitializers patch to apply")
        if address_map and tag != "cctp2_minter" and sum("P3" in a for a in applied) != 1:
            sys.exit(f"[{tag}] expected exactly one contract address mapping patch")
        compile_tree(tag, tree, mf, case_dir / JOINT_ARTIFACT_DIR, contract)


def compile_tree(tag: str, tree: Path, mf: dict, out_dir: Path, contract: str) -> None:
    """Compile a multi-file source tree as the joint lane compiles case `tag`: the lane's flags, the research
    divergences and the case's --ensure-budget entry points. Upgrade eras (gen_upgrades.py) compile the same way."""
    out_dir.mkdir(exist_ok=True)
    cmd = [
        str(PUYA_SOL),
        "--source", str(tree / mf["main"]),
        *[a for f in mf["files"] for a in ("--source", str(tree / f))],
        "--import-path", str(tree),
        *[a for r in mf["remappings"] for a in ("--remapping", r)],
        *JOINT_LANE_ARGS,
        *[a for d in RESEARCH_DIVERGENCES for a in ("--allow-divergence", d)],
        *[a for b in ENSURE_BUDGET.get(tag, []) for a in ("--ensure-budget", b)],
        *shlex.split(os.environ.get("PUYA_SOL_EXTRA_ARGS", "")),  # as in the test harness
        "--puya-path", str(PUYA),
        "--output-dir", str(out_dir),
    ]
    res = subprocess.run(cmd, capture_output=True, text=True, timeout=900)
    if res.returncode != 0:
        print(res.stdout[-2000:])
        print(res.stderr[-2000:])
        sys.exit(f"[{tag}] compile failed")
    size = (out_dir / f"{contract}.approval.bin").stat().st_size
    print(f"[{tag}] {contract}: {size} bytes approval")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("cases", nargs="?", type=Path, default=HERE / "cases")
    parser.add_argument("--address-config", type=Path,
                        help="explicit historical-address to application-ID mapping from a joint config")
    args = parser.parse_args()
    address_map = None
    if args.address_config:
        config = json.loads(args.address_config.read_text())
        address_map = {item["address"]: int(item["app_id"])
                       for item in [*config["cases"].values(), config["stub"]]}
    for tag, contract in TAGS.items():
        build(args.cases, tag, contract, address_map)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
