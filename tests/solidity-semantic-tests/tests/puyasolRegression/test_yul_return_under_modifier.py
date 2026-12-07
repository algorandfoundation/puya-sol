"""A Yul `return(p, n)` in the body of a public or external function that has a modifier ends the whole call.

On the EVM the return ends the call where it stands: what the modifier has after `_` does not run, and a second `_`
does not run the body again. Under the ARC-4 profile the body of such a function returned the decoded value from its
own subroutine, to the modifier's link that had called it, and the link went on: under `modifier twice() { _; _; }`
the body ran twice, and under `modifier bounded() { _; require(counter < 100); }` a call that solc answers reverted.
The same with the `return` inside a Yul function, with a size known only at run time, and in a conditional branch.
Under the EVM profile the raw bytes already ended the call.

The last two columns are solc 0.8.38 (1835d247) on py-evm: what the call returns (None: it reverts) and what
`state()`, (counter, runs, marks), returns after it. The legacy and the via-IR pipeline agree on every call. The
calls are made in this order on one application. Beside the calls that take such a `return` are the neighbouring
shapes, which keep solc's results: a branch that does not take the `return` (`conditional` with false), a modifier
with nothing after `_` (`guardedOnly`), a function without results, whose bytes are returned as they are (`quiet`),
and a function also reached by an internal call (`inner`, `outer`).
"""
from eth_abi import decode

from framework import as_int
from framework.dual import compile_app, dual_call
from framework.evm import return_data

CALLS = (  # signature, arguments, returned types, solc's values, solc's state() afterwards
    ("checked(uint256)", (200,), ("uint256",), (200,), (200, 0, 0)),
    ("throughYulFunction(uint256)", (300,), ("uint256",), (300,), (300, 0, 0)),
    ("sized(uint256,uint256)", (400, 32), ("uint256",), (400,), (400, 0, 0)),
    ("pair(uint256)", (500,), ("uint256", "uint8"), (500, 7), (500, 0, 0)),
    ("conditional(uint256,bool)", (600, True), ("uint256",), (600,), (600, 0, 0)),
    ("conditional(uint256,bool)", (50, False), ("uint256",), (7,), (50, 0, 0)),
    ("conditional(uint256,bool)", (700, False), ("uint256",), None, (50, 0, 0)),
    ("nested(uint256)", (800,), ("uint256",), (800,), (800, 0, 0)),
    ("guardedOnly(uint256)", (950,), ("uint256",), (950,), (950, 0, 0)),
    ("quiet(uint256)", (1000,), (), (), (1000, 0, 0)),
    ("inner(uint256)", (1100,), ("uint256",), (1100,), (1100, 0, 0)),
    ("outer(uint256)", (1200,), ("uint256",), (1200,), (1200, 0, 0)),
    ("guarded(uint256)", (900,), ("uint256",), (900,), (900, 0, 0)),
    ("repeated(uint256)", (5,), ("uint256",), (5,), (900, 1, 0)),
)
# solc's return data of `quiet(1000)`, which declares no result.
QUIET_DATA = (1000).to_bytes(32, "big")


def returned(harness, app, profile, signature, arguments, kinds):
    """(the values the call returns as ints, or None when it reverts; its Result)."""
    result = dual_call(harness, app, profile, signature, arguments, raw=True, allow_revert=True)
    if result.reverted:
        return None, result
    if not kinds:
        return (), result
    values = (decode(list(kinds), return_data(result)) if profile == "evm"
              else result.abi_return if len(kinds) > 1 else (result.abi_return,))
    return tuple(as_int(value) for value in values), result


def test_a_yul_return_under_a_modifier_ends_the_call(harness, via_ir, profile):
    app = harness.deploy(compile_app(harness, "yul_return_under_modifier", via_ir, profile), "YulReturnUnderModifier")
    wrong = []
    for signature, arguments, kinds, values, state in CALLS:
        got, result = returned(harness, app, profile, signature, arguments, kinds)
        after = dual_call(harness, app, profile, "state()", (), ("uint256",) * 3)
        if (got, after) != (values, state):
            wrong.append((signature, arguments, "returns", got, "state", after, "solc", values, state))
        if signature.startswith("quiet(") and not result.reverted and return_data(result) != QUIET_DATA:
            wrong.append((signature, arguments, "return data", return_data(result).hex(), "solc", QUIET_DATA.hex()))
    assert not wrong, wrong
