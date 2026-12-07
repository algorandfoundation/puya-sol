"""A modifier's `storage` parameter named like the modified function's parameter or named return.

In slot mode the modifier parameter was bound as a slot handle under its plain name, overwriting
the function's same-named variable on the way to `_`: `closeWide(3)` returned the slot hash and
wrote `positions[<hash>]` (silently), and a uint64 parameter crashed puya (phi type error). The two
shapes live in separate files so each fails on its own (one crash fails the whole unit). Expectations: legacy and via-IR solc
0.8.34.
"""
import pytest

from framework import as_int
from framework.revert import ErrorString

SOURCE = "puyasolRegression/contracts/modifier_storage_param_shadow.sol"
NARROW = "puyasolRegression/contracts/modifier_storage_param_shadow_narrow.sol"
MODES = [
    pytest.param({}, id="default"),
]


def _app(harness, mode, source, name):
    return harness.deploy(harness.compile(source, **mode), name, extra_funding_microalgos=4_000_000)


@pytest.mark.parametrize("mode", MODES)
def test_same_width_parameter_keeps_its_value(harness, mode):
    app = _app(harness, mode, SOURCE, "ModifierStorageParamShadow")
    harness.call(app, "open(uint256,uint256)", 3, 50)
    harness.call(app, "open(uint256,uint256)", 5, 70)
    assert as_int(harness.call(app, "amount(uint256)", 5).abi_return) == 75
    assert as_int(harness.call(app, "close(uint256)", 3).abi_return) == 3
    assert as_int(harness.call(app, "last()").abi_return) == 3
    assert harness.call(app, "isOpen(uint256)", 3).abi_return is False
    assert harness.call(app, "close(uint256)", 3, expect_revert=ErrorString('closed')).reverted


@pytest.mark.parametrize("mode", MODES)
def test_narrow_parameter_compiles_and_keeps_its_value(harness, mode):
    app = _app(harness, mode, NARROW, "ModifierStorageParamShadowNarrow")
    harness.call(app, "open(uint256,uint256)", 4, 60)
    assert as_int(harness.call(app, "close64(uint64)", 4).abi_return) == 4
    assert harness.call(app, "isOpen(uint256)", 4).abi_return is False
    assert harness.call(app, "close64(uint64)", 4, expect_revert=ErrorString('closed')).reverted
