"""An internal function pointer called inside a library, whose targets are library functions with named return lists
(three values, and one). Results are solc 0.8.38's on py-evm, the same under both of its code generators."""
import pytest

from framework.dual import compile_app, dual_call

CASES = (  # x, p, pick(x, p), one(x, p)
    (5, True, (6, 5, 2), 10),
    (5, False, (4, 5, 3), -5),
    (-7, True, (-6, -7, 2), -14),
    (-7, False, (-8, -7, 3), 7),
    (0, True, (1, 0, 2), 0),
    (0, False, (-1, 0, 3), 0),
)


@pytest.mark.parametrize("profile", ["arc4", "evm"])
def test_a_library_pointer_to_functions_with_named_returns(harness, via_ir, profile):
    app = harness.deploy(compile_app(harness, "library_pointer_named_returns", via_ir, profile), "Pools")
    wrong = []
    for x, p, picked, one in CASES:
        calls = (("pick(int256,bool)", ("int256",) * 3, picked), ("first(int256,bool)", ("int256",), picked[:1]),
                 ("one(int256,bool)", ("int256",), (one,)))
        for signature, returns, expected in calls:
            got = dual_call(harness, app, profile, signature, (x, p), returns, signed=True)
            if got != expected:
                wrong.append((signature, x, p, got, expected))
    assert not wrong
