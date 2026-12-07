"""UPSTREAM.txt: how each contract of the mirrored categories compares with solc's semantic tests at the commit the
`solidity` submodule pins, the notice of copied and modified files that NOTICE.md explains.

    python3 -m framework.upstream_notice --write    # after adding, changing or removing a mirrored contract
    python3 -m framework.upstream_notice            # exit 1 when UPSTREAM.txt is stale
"""
import hashlib
import subprocess
import sys

from .paths import PUYA_SOL_ROOT, SEMANTIC_TESTS_DIR, TESTS_DIR

SOLIDITY = PUYA_SOL_ROOT / "solidity"
UPSTREAM = SOLIDITY / "test" / "libsolidity" / "semanticTests"
NOTICE_LIST = SEMANTIC_TESTS_DIR / "UPSTREAM.txt"
OWN_CATEGORIES = {"puyasolRegression", "avmStdlib"}


def render() -> str:
    """One line per mirrored contract: `<path> identical <upstream>`, `<path> modified <upstream>` (a file of that
    name upstream, preferring the same category) or `<path> not-upstream`."""
    by_hash, by_name = {}, {}
    for path in sorted(UPSTREAM.rglob("*.sol")):
        by_hash.setdefault(hashlib.sha256(path.read_bytes()).hexdigest(), path)
        by_name.setdefault(path.name, []).append(path)
    commit = subprocess.run(["git", "-C", str(SOLIDITY), "rev-parse", "--short=9", "HEAD"], check=True,
                            capture_output=True, text=True).stdout.strip()
    lines = [f"# Each contract of tests/<category>/contracts/ (all categories but {', '.join(sorted(OWN_CATEGORIES))})",
             f"# against test/libsolidity/semanticTests of solc {commit}; NOTICE.md says what the words mean.",
             "# Regenerate: python3 -m framework.upstream_notice --write"]
    for path in sorted(TESTS_DIR.glob("*/contracts/*.sol")):
        category = path.parent.parent.name
        if category in OWN_CATEGORIES:
            continue
        mine = path.relative_to(SEMANTIC_TESTS_DIR).as_posix()
        same = by_hash.get(hashlib.sha256(path.read_bytes()).hexdigest())
        named = by_name.get(path.name, [])
        in_category = [other for other in named if other.relative_to(UPSTREAM).parts[0] == category]
        candidates = [same] if same else in_category if len(in_category) == 1 else named
        if not candidates:
            lines.append(f"{mine} not-upstream")
            continue
        origin = " or ".join(other.relative_to(UPSTREAM).as_posix() for other in candidates)
        lines.append(f"{mine} {'identical' if same else 'modified'} {origin}")
    return "\n".join(lines) + "\n"


def main(argv: list[str]) -> int:
    text = render()
    if "--write" in argv:
        NOTICE_LIST.write_text(text)
        return 0
    if not NOTICE_LIST.exists() or NOTICE_LIST.read_text() != text:
        print(f"{NOTICE_LIST.name} is stale: python3 -m framework.upstream_notice --write", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
