"""Modifier frames take their memory decisions from their own callable: the chain links of a function's modifiers
from the function, a shared guard from its modifier. They used the program-wide default (memory objects kept,
because assembly elsewhere reads the free-memory pointer) while the memory representation had planned the modifier
locals per invoking function, so an element write `parts[0] = x` targeted a re-read copy (puya "unsupported
assignment target"; UnimoonTreasury in the full-compilation bench). Expectations: Solidity's semantics."""

import pytest

from framework.dual import compile_app, invoke


@pytest.mark.parametrize("via_ir", [False, True], ids=["legacy", "via-ir"])
@pytest.mark.parametrize("profile", ["arc4", "evm"])
def test_modifier_memory_frames(harness, via_ir, profile):
    artifacts = compile_app(harness, "modifier_memory_frames", via_ir, profile)
    app = harness.deploy(artifacts, "ModifierMemoryFrames")
    assert invoke(harness, app, profile, "single(uint256)", [5]) == (15,)
    assert invoke(harness, app, profile, "a()") == (15 + 0xB2,)
    assert invoke(harness, app, profile, "b()") == (15 + 2 * 0xB2 + 1,)
    assert invoke(harness, app, profile, "first()") == (0xA1,)
    assert invoke(harness, app, profile, "total()") == (15 + 2 * 0xB2,)
