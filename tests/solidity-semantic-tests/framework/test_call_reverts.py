"""A call that reverts raises unless the caller expected or allowed the revert;
a call expected to revert raises when it succeeds; a simulation returns either."""

import pytest

import framework.call as call_module
from framework.call import CallError, Result, UnexpectedRevert, UnexpectedSuccess, WrongFailure


@pytest.fixture
def reverting(monkeypatch):
    result = Result(reverted=True, fail_message="logic eval error: assert failed pc=7")
    monkeypatch.setattr(call_module, "_unchecked_call", lambda *args, **kwargs: result)
    monkeypatch.setattr(call_module, "_unchecked_call_raw", lambda *args, **kwargs: result)
    return result


def test_unexpected_revert_raises_with_the_avm_reason(reverting):
    with pytest.raises(UnexpectedRevert, match=r"f\(\) reverted: logic eval error: assert failed pc=7"):
        call_module.call(None, None, "f()")
    with pytest.raises(UnexpectedRevert, match="raw call 0x01020304 reverted"):
        call_module.call_raw(None, None, b"\x01\x02\x03\x04")
    with pytest.raises(UnexpectedRevert, match="bare call reverted"):
        call_module.call_raw(None, None, None)


def test_a_result_names_what_failed():
    assert Result(abi_return=3).failure is None
    assert Result(reverted=True, fail_message="logic eval error: assert failed pc=7").failure == "revert"
    assert Result(reverted=True, fail_message="logic eval error: attempt to self-call").failure == "self-call"
    assert Result(reverted=True, fail_message="logic eval error: unavailable App 2").failure == "references"


def test_expected_or_allowed_revert_returns_the_result(reverting):
    assert call_module.call(None, None, "f()", expect_revert=True) is reverting
    assert call_module.call(None, None, "f()", allow_revert=True) is reverting
    assert call_module.call_raw(None, None, b"\x01\x02\x03\x04", expect_revert=True) is reverting
    assert call_module.call_raw(None, None, None, allow_revert=True) is reverting


def test_success_is_returned_unchanged(monkeypatch):
    result = Result(abi_return=3)
    monkeypatch.setattr(call_module, "_unchecked_call", lambda *args, **kwargs: result)
    monkeypatch.setattr(call_module, "_unchecked_call_raw", lambda *args, **kwargs: result)
    assert call_module.call(None, None, "f()") is result
    assert call_module.call_raw(None, None, None) is result


def test_expected_revert_that_succeeds_raises(monkeypatch):
    result = Result(abi_return=3)
    monkeypatch.setattr(call_module, "_unchecked_call", lambda *args, **kwargs: result)
    monkeypatch.setattr(call_module, "_unchecked_call_raw", lambda *args, **kwargs: result)
    with pytest.raises(UnexpectedSuccess, match=r"f\(\) was expected to revert but succeeded"):
        call_module.call(None, None, "f()", expect_revert=True)
    with pytest.raises(UnexpectedSuccess, match="bare call was expected to revert"):
        call_module.call_raw(None, None, None, expect_revert=True)
    assert call_module.call(None, None, "f()", allow_revert=True) is result


def test_simulation_returns_either_outcome(monkeypatch):
    for result in (Result(abi_return=3), Result(reverted=True, fail_message="assert failed")):
        seen = []

        def unchecked(*args, **kwargs):
            seen.append(kwargs["expect_revert"])
            return result
        monkeypatch.setattr(call_module, "_unchecked_call", unchecked)
        monkeypatch.setattr(call_module, "_unchecked_call_raw", unchecked)
        assert call_module.call(None, None, "f()", simulate=True) is result
        assert call_module.call_raw(None, None, None, simulate=True) is result
        assert seen == [True, True], "simulate=True must simulate, never submit"


def test_missing_method_is_an_error_even_when_a_revert_is_expected():
    class Localnet:
        algod = None
        account = type("Account", (), {"address": "A", "private_key": "k", "signer": object()})()

    class App:
        app_spec = type("Spec", (), {"methods": []})()

    with pytest.raises(CallError, match=r"method not found in app_spec: g\(\)"):
        call_module.call(Localnet(), App(), "g()", expect_revert=True)


FEE = "logic eval error: group fee 0.0A too small (needs 1mA more) []transactions.SignedTxnWithAD{...}"
SELF_CALL = "logic eval error: attempt to self-call. Details: app=7, pc=143, opcodes=itxn_submit"
ASSERT = "logic eval error: assert failed pc=7. Details: app=7, pc=7, opcodes=assert"


def failing(monkeypatch, message):
    result = Result(reverted=True, fail_message=message)
    monkeypatch.setattr(call_module, "_unchecked_call", lambda *args, **kwargs: result)
    monkeypatch.setattr(call_module, "_unchecked_call_raw", lambda *args, **kwargs: result)
    return result


@pytest.mark.parametrize("message, found", [(FEE, "fee"), (SELF_CALL, "self-call"), ("", "unknown"),
                                            ("Connection reset by peer", "unknown")])
def test_an_expected_revert_is_a_failure_of_the_program(monkeypatch, message, found):
    failing(monkeypatch, message)
    with pytest.raises(WrongFailure, match=rf"f\(\) was expected to fail on revert but failed on {found}"):
        call_module.call(None, None, "f()", expect_revert=True)
    with pytest.raises(WrongFailure, match=f"bare call was expected to fail on revert but failed on {found}"):
        call_module.call_raw(None, None, None, expect_revert=True)


def test_a_named_platform_failure_is_expected_and_no_other(monkeypatch):
    result = failing(monkeypatch, SELF_CALL)
    assert call_module.call(None, None, "f()", expect_revert="self-call") is result
    assert call_module.call_raw(None, None, None, expect_revert=("revert", "self-call")) is result
    with pytest.raises(WrongFailure, match="expected to fail on budget but failed on self-call"):
        call_module.call(None, None, "f()", expect_revert="budget")
    failing(monkeypatch, ASSERT)
    with pytest.raises(WrongFailure, match="expected to fail on self-call but failed on revert"):
        call_module.call(None, None, "f()", expect_revert="self-call")
    with pytest.raises(UnexpectedSuccess):
        monkeypatch.setattr(call_module, "_unchecked_call", lambda *args, **kwargs: Result(abi_return=1))
        call_module.call(None, None, "f()", expect_revert="self-call")


def test_allowed_reverts_and_simulations_accept_any_failure(monkeypatch):
    result = failing(monkeypatch, FEE)
    assert call_module.call(None, None, "f()", allow_revert=True) is result
    assert call_module.call(None, None, "f()", simulate=True) is result


def test_an_expected_revert_is_simulated_until_its_fees_settle(monkeypatch):
    """Inner transactions take their fees from the outer call, and algod reports the shortfall one level at a
    time: the simulation is repeated with a doubling fee until the failure is something else."""
    outcomes = [Result(reverted=True, fail_message=FEE)] * 3 + [Result(reverted=True, fail_message=ASSERT)]
    bumps = []

    def build(bump):
        bumps.append(bump)
        return len(bumps) - 1
    monkeypatch.setattr(call_module, "_simulate_for_revert", lambda algod, attempt: outcomes[attempt])
    result, bump = call_module._simulate_settled(None, build)
    assert result.fail_message == ASSERT and bumps == [0, 2000, 4000, 8000] and bump == 8000

    bumps.clear()
    monkeypatch.setattr(call_module, "_simulate_for_revert",
                        lambda algod, attempt: Result(reverted=True, fail_message=FEE))
    result, bump = call_module._simulate_settled(None, build)
    assert len(bumps) == 11 and bump == 2000 * 2**9 and "too small" in result.fail_message
