"""A function invoking a virtual modifier runs the host's OVERRIDE: the override's body facts apply.

Caller edges named the declared (base) modifier, so facts from the override never reached the
function: its `calldataload(4)` read the synthetic blob (105 instead of 5), an unnamed memory return
initializer was elided (free pointer 192 instead of 256), and a raw `return` inside `this.f()` did
not stop the outer modifier (afterCount 1 instead of 0). The non-virtual `C` variants are controls.
Expectations: legacy and via-IR solc 0.8.34.
"""
import pytest

from framework import as_int

FACTS = "puyasolRegression/contracts/modifier_override_facts.sol"
RETURN = "puyasolRegression/contracts/modifier_override_return.sol"
MODES = [pytest.param({}, id="via-ir"), pytest.param({"via_yul_behavior": False}, id="legacy")]


def value(harness, app, sig, *args):
    return as_int(harness.call(app, sig, *args, extra_fee=10_000).abi_return)


@pytest.mark.parametrize("mode", MODES)
@pytest.mark.parametrize("variant", ["V", "C"])
def test_calldata_read_in_modifier(harness, mode, variant):
    app = harness.deploy(harness.compile(FACTS, **mode), "VDerived")
    assert value(harness, app, f"entry{variant}(uint256)", 5) == 106
    assert value(harness, app, f"seen{variant}()") == 5


@pytest.mark.parametrize("mode", MODES)
@pytest.mark.parametrize("variant", ["V", "C"])
def test_memory_return_observed_by_modifier(harness, mode, variant):
    app = harness.deploy(harness.compile(FACTS, **mode), "VDerived")
    assert value(harness, app, f"run{variant}()") == 1
    assert value(harness, app, f"fmp{variant}()") == 256


@pytest.mark.parametrize("mode", MODES)
@pytest.mark.parametrize("variant,expected", [("V", 99), ("C", 77)])
def test_raw_return_in_self_called_modifier(harness, mode, variant, expected):
    app = harness.deploy(harness.compile(RETURN, **mode), "RDerived")
    assert value(harness, app, f"callSelf{variant}()") == expected
    assert value(harness, app, "afterCount()") == 0


@pytest.mark.parametrize("mode", MODES)
def test_function_pointers_resolve_overrides(harness, mode):
    app = harness.deploy(harness.compile(RETURN, **mode), "RDerived")
    assert value(harness, app, "viaStablePtr()") == 2
    assert value(harness, app, "viaStableInternal()") == 20
    assert value(harness, app, "viaSuperPtr()") == 10
