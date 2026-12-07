"""A storage-reference parameter that every call passes the same declared slot reads and writes its words through
the page helpers, in a library function, a free function and an internal function alike; a parameter called with
two slots keeps the generic word access. Results are solc 0.8.38's on py-evm, the same under both of its code
generators."""
import re
from pathlib import Path

import pytest

from framework.dual import compile_app, compile_source, dual_call

CONTRACTS = Path(__file__).parent / "contracts"
RUNS = ((1, 1, 3, 4, 0), (4, 2, 6, 8, 0))


@pytest.mark.parametrize("profile", ["arc4", "evm"])
def test_storage_reference_parameters(harness, via_ir, profile):
    app = harness.deploy(compile_app(harness, "storage_reference_parameter_pages", via_ir, profile), "Pages")
    got = [dual_call(harness, app, profile, "run()", (), ("uint256",) * 5) for _ in RUNS]
    assert got == list(RUNS)


def word_helpers(method):
    """The word helpers a method's body calls: `page`, `far` or `storage` (the generic one)."""
    found = set()

    def walk(node):
        if isinstance(node, dict):
            target = node.get("target")
            if node.get("_type") == "SubroutineCallExpression" and isinstance(target, dict):
                name = target.get("target", "").split(".")[0]
                if match := re.fullmatch(r"__puyasol___(page|far|storage)_(read|write)\w*", name):
                    found.add(match.group(1))
            for value in node.values():
                walk(value)
        elif isinstance(node, list):
            for value in node:
                walk(value)

    walk(method["body"])
    return found


@pytest.mark.parametrize("profile", ["arc4", "evm"])
def test_a_constant_slot_parameter_takes_the_page_helpers(tmp_path, profile):
    source = (CONTRACTS / "storage_reference_parameter_pages.sol").read_text()
    result, roots, _ = compile_source(tmp_path, source, extra=("--contract-abi", profile))
    assert result.returncode == 0, result.stderr[-2000:]
    # Each function by the line it is declared on (an internal function's member is named by its id).
    lines = (tmp_path / "Main.sol").read_text().split("\n")
    line_of = {name: next(i + 1 for i, text in enumerate(lines) if f"function {name}(" in text)
               for name in ("bump", "bumpFree", "bumpOwn", "both")}
    pages = next(root for root in roots if root.get("_type") == "Contract" and root["name"] == "Pages")
    helpers = {name: word_helpers(method) for method in pages["methods"]
               for name, line in line_of.items() if method["source_location"]["line"] == line}
    assert helpers == {"bump": {"page"}, "bumpFree": {"page"}, "bumpOwn": {"page"}, "both": {"storage"}}
