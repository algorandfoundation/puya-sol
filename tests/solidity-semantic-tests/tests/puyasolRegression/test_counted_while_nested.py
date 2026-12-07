"""A counted `while` (`uint256 j = ...; while (j < bound) { ...; j++; }`) that is a statement of another counted
`while`'s body runs on a uint64 counter, as one in any other block does. Its counter stays a 256-bit one where the
rule does not hold: it is read after the loop (by a later statement of the body, or by the outer loop's step), its
bound is a 256-bit value, or it starts at a variable.

Values from solc 0.8.39 on py-evm, the same under both code generators."""
import re

import pytest
from framework.compile import awst_roots
from framework.dual import awst_nodes, body_method, compile_app, invoke

CALLS = (
    ("nested(bytes)", (b"",), 0), ("nested(bytes)", (bytes([1, 2, 3]),), 99),
    ("threeDeep(uint8)", (0,), 0), ("threeDeep(uint8)", (3,), 2997),
    ("triangle(uint8)", (5,), 40), ("twoPairs(uint8)", (4,), 128),
    ("readAfter(uint8)", (3,), 9009), ("readByStep(uint8)", (7,), 9),
    ("returnsBefore(uint8)", (1,), 1), ("returnsBefore(uint8)", (5,), 17),
    ("returnsInside(uint8)", (1,), 1), ("returnsInside(uint8)", (4,), 15),
    ("wideBound(uint256)", (3,), 6), ("wideBound(uint256)", (2**200,), 10),
    ("boundWrittenOutside(uint8)", (4,), 16), ("inFor(uint8)", (3,), 0),
)
# function: the counters of its loops that stay 256-bit variables
WIDE = {"nested": set(), "threeDeep": set(), "triangle": {"j"}, "twoPairs": set(), "readAfter": {"j"},
        "readByStep": {"i", "j"}, "returnsBefore": set(), "returnsInside": set(), "wideBound": {"j"},
        "boundWrittenOutside": set(), "inFor": set()}
# a counter's variable: its name, the declaration's id, and `_u64` on the uint64 form
COUNTER = re.compile(r"([ijk])~\d+(_u64)?")


@pytest.mark.parametrize("profile", ["arc4", "evm"])
def test_a_counted_while_in_a_counted_while(harness, via_ir, profile):
    artifacts = compile_app(harness, "counted_while_nested", via_ir, profile)
    (contract,) = [root for root in awst_roots(artifacts) if root.get("_type") == "Contract"]
    for function, wide in WIDE.items():
        forms = {}
        for node in awst_nodes(body_method(contract["methods"], function)):
            if node.get("_type") == "VarExpression" and (counter := COUNTER.fullmatch(node["name"])):
                forms.setdefault(counter[1], set()).add("uint64" if counter[2] else "wide")
        assert all(len(form) == 1 for form in forms.values()), (function, forms)
        assert {name for name, form in forms.items() if form == {"wide"}} == wide, (function, forms)
    app = harness.deploy(artifacts, "CountedWhileNested")
    wrong = [(call, arguments, got, value) for call, arguments, value in CALLS
             if (got := invoke(harness, app, profile, call, arguments)) != (value,)]
    assert not wrong, wrong
