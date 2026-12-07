"""Conditionals whose branches return nothing run the chosen branch as a statement."""

import pytest
from Crypto.Hash import keccak
from eth_abi import decode, encode

from framework import as_int

FIXTURE = "puyasolRegression/contracts/void_conditional.sol"


def call(harness, app, profile, signature, args=(), returns=()):
    if profile == "arc4":
        result = harness.call(app, signature, *args).abi_return
        return () if not returns else (tuple(result) if len(returns) > 1 else (result,))
    types = [t for t in signature[signature.index("(") + 1:-1].split(",") if t]
    selector = keccak.new(digest_bits=256, data=signature.encode()).digest()[:4]
    result = harness.call_raw(app, selector, extra_args=(encode(types, list(args)),) if types else ())
    return tuple(decode(list(returns), result.logs[-1][4:])) if returns else ()


def value(harness, app, profile, signature, kind="uint256"):
    (v,) = call(harness, app, profile, signature, (), [kind])
    return v if kind == "bool" else as_int(v)


@pytest.mark.parametrize("via_ir", [False, True])
@pytest.mark.parametrize("profile", ["arc4", "evm"])
def test_void_conditionals(harness, profile, via_ir):
    app = harness.compile_and_deploy(FIXTURE, contract_name="VoidConditional",
                                     via_yul_behavior=via_ir, extra_args=["--contract-abi", profile])
    assert value(harness, app, profile, "count()") == 1  # the constructor's true branch
    for c in (True, False, True):
        call(harness, app, profile, "statement(bool)", (c,))
        assert bool(value(harness, app, profile, "paused()", "bool")) is c
        call(harness, app, profile, "returned(bool)", (not c,))
        assert bool(value(harness, app, profile, "paused()", "bool")) is (not c)
    call(harness, app, profile, "returnedPlain()")
    assert bool(value(harness, app, profile, "paused()", "bool")) is False
    total = 1
    for a, b, add in ((True, True, 1), (True, False, 2), (False, True, 3), (False, False, 3)):
        call(harness, app, profile, "nested(bool,bool)", (a, b))
        total += add
        assert value(harness, app, profile, "count()") == total
    # Branch arguments evaluate only in the chosen branch; the post-increment is visible after it.
    call(harness, app, profile, "withEffects(bool,uint256)", (True, 5))
    total += 5
    assert value(harness, app, profile, "count()") == total
    call(harness, app, profile, "withEffects(bool,uint256)", (False, 5))
    total += 105
    assert value(harness, app, profile, "count()") == total
    assert value(harness, app, profile, "logLength()") == 2
    assert [as_int(call(harness, app, profile, "log(uint256)", (i,), ["uint256"])[0]) for i in (0, 1)] == [6, 5]
    for c, add in ((True, 10), (False, 20)):
        call(harness, app, profile, "inModifier(bool)", (c,))
        total += add
        assert value(harness, app, profile, "count()") == total
    call(harness, app, profile, "libraryCall(bool,uint256)", (True, 7))
    call(harness, app, profile, "libraryCall(bool,uint256)", (False, 8))
    assert value(harness, app, profile, "logLength()") == 3
