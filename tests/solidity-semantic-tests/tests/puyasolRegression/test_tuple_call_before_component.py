"""A tuple component runs before the statements a later component needs.

The other direction of test_tuple_component_order.py. A component whose value stayed inline (a call) ran after the
statements a later component's lowering queues ahead of the tuple: the read and the check of a 256-bit `-`, `/` or
`%`, of narrow checked arithmetic, of a unary minus, of an index, the branches of a conditional or of `&&`. So
`return (burn(), total - 1)` read `total` before `burn()` wrote it and gave (9, 9) where solc gives (9, 8), and
`return (fail(x), x / y)` checked the divisor before `fail` could revert with its error. A function with a
reference result (a storage pointer, a memory object held by its offset) returns its components one by one and
ordered none of them: there `return (x, x++, s)` read `x` after the increment too.

Every function sets the state it reads, so a value does not depend on the calls before it. Expected values: solc
0.8.38 on py-evm; `--via-ir` and the legacy pipeline agree on every call.
"""
from framework.dual import compile_app, dual_call, invoke
from framework.revert import Check, Panic

UINT2 = ("uint256", "uint256")
UINT3 = ("uint256", "uint256", "uint256")
MAX = 2**256 - 1

# signature, arguments, result types, solc's results
CALL_THEN_QUEUED = (
    ("ret()", (), UINT2, (9, 8)),
    ("retNarrow()", (), ("uint8", "uint8"), (6, 7)),
    ("assign()", (), UINT2, (9, 8)),
    ("declare()", (), UINT2, (9, 8)),
    ("divide()", (), UINT2, (9, 4)),
    ("negate()", (), ("uint256", "int256"), (9, 4)),
    ("index()", (), UINT2, (9, 90)),
    ("conditional(bool)", (True,), UINT2, (9, 4)),
    ("conditional(bool)", (False,), UINT2, (9, 0)),
    ("shortCircuit()", (), ("uint256", "bool"), (9, True)),
    ("three()", (), UINT3, (10, 9, 8)),
    ("nested()", (), UINT3, (9, 8, 9)),
    ("viewCall()", (), UINT2, (9, 8)),
    ("conditionalTuple(bool)", (True,), UINT2, (9, 8)),
    ("conditionalTuple(bool)", (False,), UINT2, (9, 9)),
    ("pointerBinding()", (), UINT3, (9, 8, 3)),
)
REFERENCE_RESULTS = (
    ("slotResult()", (), UINT3, (9, 8, 3)),
    ("slotResultWrite()", (), UINT3, (1, 1, 3)),
    ("memoryResult()", (), UINT3, (9, 8, 7)),
    ("memoryResultWrite()", (), UINT3, (1, 1, 7)),
)
# Components that need no ordering: the same values before and after the rule.
UNORDERED = (
    ("plainRead()", (), UINT2, (9, 9)),
    ("readsOnly(uint256,uint256)", (5, 3), UINT2, (10, 2)),
    ("payload(uint256,uint256)", (0, 5), UINT2, (0, 0)),
)
STOP_7 = (7).to_bytes(32, "big")  # the body of Stop(7); its selector differs between the profiles


def _app(harness, via_ir, profile):
    return harness.deploy(compile_app(harness, "tuple_call_before_component", via_ir, profile),
                          "TupleCallBeforeComponent")


def _results(harness, app, profile, calls):
    return {(signature, arguments): invoke(harness, app, profile, signature, arguments, returns)
            for signature, arguments, returns, _ in calls}


def _expected(calls):
    return {(signature, arguments): expected for signature, arguments, _, expected in calls}


def test_call_runs_before_a_later_components_statements(harness, via_ir, profile):
    app = _app(harness, via_ir, profile)
    assert _results(harness, app, profile, CALL_THEN_QUEUED) == _expected(CALL_THEN_QUEUED)


def test_components_of_a_return_with_a_reference_result(harness, via_ir, profile):
    app = _app(harness, via_ir, profile)
    assert _results(harness, app, profile, REFERENCE_RESULTS) == _expected(REFERENCE_RESULTS)


def test_the_earlier_components_failure_is_reported(harness, via_ir, profile):
    app = _app(harness, via_ir, profile)

    def revert_data(signature, arguments, reason):
        result = dual_call(harness, app, profile, signature, arguments, raw=True, reverts=reason)
        assert result.reverted, signature
        return result.revert_data

    # solc: Stop(7) from the first component, not the second one's Panic(0x12).
    data = revert_data("payload(uint256,uint256)", (7, 0), Check("Stop"))
    assert len(data) == 36 and data[4:] == STOP_7, data.hex()
    # solc: Panic(0x11) from `a + b`, not Stop(7) from the second component. A failed check carries no payload on
    # the AVM (docs/src/content/docs/evm/wire-conventions.md, "Panic codes").
    assert revert_data("payloadLater(uint256,uint256,uint256)", (MAX, 1, 7), Panic(0x11)) == b""
    # solc: Stop(7) when the first component does not fail.
    data = revert_data("payloadLater(uint256,uint256,uint256)", (1, 1, 7), Check("Stop"))
    assert len(data) == 36 and data[4:] == STOP_7, data.hex()


def test_components_that_need_no_ordering(harness, via_ir, profile):
    app = _app(harness, via_ir, profile)
    assert _results(harness, app, profile, UNORDERED) == _expected(UNORDERED)
