"""A SingleEvaluation id names one evaluation of a function: the backend takes two nodes with equal ids and equal
sources for the same evaluation. The passes that run after a contract is built add evaluations to its bodies, and
their ids must not repeat one the body already has."""
import json
from pathlib import Path

import pytest

from framework.dual import awst_expanded, awst_nodes, compile_source

CONTRACTS = Path(__file__).parent / "contracts"


def functions(roots):
    """(name, node) of every body: a subroutine, and a contract's programs and methods."""
    for root in roots:
        if root.get("_type") != "Contract":
            yield root.get("name") or root.get("id"), root
            continue
        for method in (root["approval_program"], root["clear_program"], *root["methods"]):
            yield f"{root['name']}.{method['member_name']}", method


# Both fixtures store through the dynamic-array and word helpers the later passes rewrite.
@pytest.mark.parametrize("fixture", ["array_push_pop_new_forms", "storage_array_copy_shrink"])
@pytest.mark.parametrize("extra", [(), ("--contract-abi", "evm"), ("--codegen", "legacy")],
                         ids=["arc4", "evm", "legacy"])
def test_an_evaluation_id_stands_on_one_source_in_a_function(tmp_path, fixture, extra):
    result, roots, _ = compile_source(tmp_path, (CONTRACTS / "evm" / f"{fixture}.sol").read_text(), extra=extra)
    assert result.returncode == 0, result.stderr[-2000:]
    repeated = []
    for name, function in functions(awst_expanded(roots)):
        sources = {}
        for node in awst_nodes(function):
            if node.get("_type") == "SingleEvaluation":
                sources.setdefault(node["_id"], set()).add(json.dumps(node["source"], sort_keys=True))
        repeated += [(name, number, len(forms)) for number, forms in sources.items() if len(forms) > 1]
    assert not repeated
