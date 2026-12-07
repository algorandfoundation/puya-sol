"""Frontend-only checks for the declaration facts used by call boundaries."""

import json
import subprocess

from .compile import _puya_sol_cmd
from .paths import TESTS_DIR


def test_reference_transfer_call_boundaries(tmp_path):
    source = TESTS_DIR / "puyasolRegression/contracts/context_reference_transfers.sol"
    command = _puya_sol_cmd(source, [], tmp_path, None, [], None, False, None, None, [])
    subprocess.run(command, check=True, capture_output=True, text=True, timeout=90)
    roots = json.loads((tmp_path / "awst.json").read_text())
    contracts = {root["name"]: root for root in roots if root["_type"] == "Contract"}
    methods = contracts["ContextOffsetDerived"]["methods"]
    references = [method for method in methods if method["args"] and method["args"][0]["name"] == "item"]
    assert references
    for method in references:
        assert [arg["name"] for arg in method["args"]] == ["item"]  # a storage reference is one slot handle
    mutations = [method for method in contracts["ContextMemoryTransfers"]["methods"]
                 if [arg["name"] for arg in method["args"]] == ["p"]]
    assert len(mutations) == 3
    # Each callee binds `p` to another name through a tuple, so the sharing
    # analysis makes `p` pointer-backed: the mutation lands in the arena and
    # no value needs threading back through the return.
    for method in mutations:
        assert method["args"][0]["wtype"]["name"] == "uint64", method["name"]
        assert method["return_type"]["name"] == "void", method["name"]
