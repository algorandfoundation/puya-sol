"""A Yul `return(p, n)` reached through an internal function ends the whole call with the region as its return data,
in a function that declares no result as in one that does: through an internal Solidity function (`viaFunction`), a Yul
function (`viaYulFunction`) and, as the control, a function with a result (`withResult`). The write after the halt does
not run. Expected values: solc 0.8.38 (1835d247) on py-evm, the same under legacy and via-IR.
"""
from framework import as_int
from framework.dual import compile_app, dual_call
from framework.evm import return_data

CALLS = (  # signature, argument, solc's return data, solc's counter() afterwards
    ("viaFunction(uint256)", 41, (41).to_bytes(32, "big"), 41),
    ("viaYulFunction(uint256)", 42, (42).to_bytes(32, "big"), 42),
    ("withResult(uint256)", 43, (43).to_bytes(32, "big"), 43),
)


def test_a_yul_return_through_an_internal_function_returns_the_region(harness, via_ir, profile):
    artifacts = compile_app(harness, "yul_return_through_internal", via_ir, profile)
    app = harness.deploy(artifacts, "YulReturnThroughInternal")
    wrong = []
    for signature, argument, data, counter in CALLS:
        result = dual_call(harness, app, profile, signature, (argument,), raw=True)
        after = as_int(dual_call(harness, app, profile, "counter()", (), ("uint256",))[0])
        if (return_data(result), after) != (data, counter):
            wrong.append((signature, "returned", return_data(result).hex(), "counter", after,
                          "solc", data.hex(), counter))
    assert not wrong, wrong
