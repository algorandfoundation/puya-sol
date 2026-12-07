"""Transient words as boxes deleted at exit. Expectations: solc 0.8.34 on the EVM.

TransientPacked.setAll() (true, 200, true, -3, 8) in one call; readAll() in the next call (false, 0, true, 0, 0);
keccakSlot(k, v) == v; no transient box survives a call. TransientSelfCall.viaCopy() (5, 9): the self-call sees
and writes the caller's transient words and its exit leaves them; outer() reverts ("reentrant"), inner() succeeds.
"""

from framework import as_int
from framework.storage_keys import transient_box_names
from framework.revert import ErrorString

FIXTURE = "puyasolRegression/contracts/transient_boxes.sol"


def _signed(value, bits=256):
    value = as_int(value)
    return value - (1 << bits) if value >= 1 << (bits - 1) else value


def test_packed_words_live_for_one_call(harness):
    app = harness.compile_and_deploy(FIXTURE, "TransientPacked")
    flag, small, same, signed, wide = harness.call(app, "setAll()").abi_return
    assert (bool(flag), as_int(small), bool(same), _signed(signed), as_int(wide)) == (True, 200, True, -3, 8)
    flag, small, zero, signed, wide = harness.call(app, "readAll()").abi_return
    assert (bool(flag), as_int(small), bool(zero), _signed(signed), as_int(wide)) == (False, 0, True, 0, 0)
    for k, v in ((1, 77), (2**200, 2**255 + 1)):
        assert as_int(harness.call(app, "keccakSlot(uint256,uint256)", k, v).abi_return) == v


def test_no_box_survives_a_call(harness):
    app = harness.compile_and_deploy(FIXTURE, "TransientPacked")
    harness.call(app, "setAndClear()")
    assert transient_box_names(harness, app) == []
    harness.call(app, "leaveSet()")
    assert transient_box_names(harness, app) == []
    assert as_int(harness.call(app, "readAll()").abi_return[4]) == 0


def test_self_call_shares_transient_words(harness):
    app = harness.deploy(harness.compile(FIXTURE), "TransientSelfCall", fund_wei=1_000_000, postinit_inner_txns=8)
    seen, after = harness.call(app, "viaCopy()", extra_fee=20_000).abi_return
    assert (as_int(seen), as_int(after)) == (5, 9)
    harness.call(app, "outer()", extra_fee=20_000, expect_revert=ErrorString("reentrant"))
    harness.call(app, "inner()", extra_fee=20_000)
    assert transient_box_names(harness, app) == []
