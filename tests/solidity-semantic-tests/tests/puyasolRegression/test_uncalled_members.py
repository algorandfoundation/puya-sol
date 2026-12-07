"""A member that is named and not called (`a.send;`, `c.f;`, `arr.pop;`, a bound `x.f;`) has no value; what it is
taken from runs once, also inside a discarded tuple. Each call returns a counter that the base expression increments.
Expected values: solc 0.8.38 on an EVM, legacy and via-IR."""
import pytest

from framework.dual import compile_app, invoke
from framework.revert import ErrorString

ADDRESS = [
    ("send_()", 1), ("transfer_()", 1), ("call_()", 1), ("delegatecall_()", 1), ("staticcall_()", 1),
    ("code_()", 1), ("codeLength()", 1), ("callOptions()", 1), ("callOptionsValue()", 2),
    ("sendReverts()", "revert"), ("sendParenthesized()", 1),
]
CONTRACT_OR_FUNCTION = [
    ("contractFunction()", 1), ("contractGetter()", 1), ("contractSelector()", 1),
    ("contractFunctionAddress()", 1), ("pointerSelector()", 1), ("pointerAddress()", 1), ("thisFunction()", 0),
]
ARRAY_OR_STRUCT = [
    ("pop_()", 1), ("length_()", 1), ("memoryLength()", 1), ("bytesLength()", 1), ("structMember()", 1),
]
BOUND_FUNCTION = [
    ("boundFunction()", 1), ("boundOnAddress()", 1), ("boundOnStruct()", 1), ("boundOnMemory()", 1),
]
TUPLE = [
    ("sendTwice()", 2), ("boundInTuple()", 2),
]


@pytest.fixture(params=[(via_ir, profile) for via_ir in (False, True) for profile in ("arc4", "evm")],
                ids=lambda p: ("via-ir" if p[0] else "legacy") + "-" + p[1])
def deployed(harness, request):
    via_ir, profile = request.param
    artifacts = compile_app(harness, "uncalled_members", via_ir, profile)
    return harness.deploy(artifacts, "UncalledMembers", fund_wei=2_000_000), profile


def run(harness, deployed, calls):
    app, profile = deployed
    for signature, expected in calls:
        if expected == "revert":
            invoke(harness, app, profile, signature, reverts=ErrorString('boom'))
        else:
            assert invoke(harness, app, profile, signature) == (expected,), signature
        invoke(harness, app, profile, "reset()", returns=())


def test_uncalled_address_member_runs_the_address_once(harness, deployed):
    run(harness, deployed, ADDRESS)


def test_uncalled_contract_or_function_member_runs_its_base_once(harness, deployed):
    run(harness, deployed, CONTRACT_OR_FUNCTION)


def test_uncalled_array_or_struct_member_runs_its_base_once(harness, deployed):
    run(harness, deployed, ARRAY_OR_STRUCT)


def test_uncalled_bound_function_runs_its_base_once(harness, deployed):
    run(harness, deployed, BOUND_FUNCTION)


def test_discarded_tuple_of_uncalled_members_runs_each_part(harness, deployed):
    run(harness, deployed, TUPLE)
