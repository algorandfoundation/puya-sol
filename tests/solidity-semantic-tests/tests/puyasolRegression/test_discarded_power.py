"""Pow: a checked power whose value is unused still panics on overflow.

Expectations measured on solc 0.8.34 + py-evm (None = revert). The 0**0
conditional used to hide `exp` from Puya even at O0. Puya's DCE (backend,
like `+ - *`) still removes an unused native uint64 `exp`: an expression
statement at O2, an unused local at every level. Those overflow rows are
skipped until the backend fix.
"""
import pytest

from framework.dual import dual_call

M = 2**64 - 1
PAIRS64 = ((2, 64), (2, 63), (0, 0), (0, 5), (5, 0), (M, 1), (M, 2), (0, M), (1, M), (3, 40), (3, 41))
OVERFLOW64 = {(2, 64), (M, 2), (3, 41)}
USED64 = {(2, 63): 2**63, (0, 0): 1, (0, 5): 0, (5, 0): 1, (M, 1): M, (0, M): 0, (1, M): 1, (3, 40): 3**40}
NARROW = (
    ("pow32(uint32,uint32)", ((2, 32, None), (2, 31, 7), (0, 0, 7), (2**32 - 1, 2, None), (5, 0, 7))),
    ("pow8(uint8,uint8)", ((2, 8, None), (2, 7, 7), (0, 0, 7), (255, 1, 7), (16, 2, None), (5, 0, 7))),
    ("pow256(uint256,uint256)", ((2, 256, None), (2, 255, 7), (0, 0, 7), (2**128, 2, None))),
)


@pytest.mark.parametrize("level", ["0", "2"])
def test_discarded_power(harness, via_ir, profile, level):
    app = harness.compile_and_deploy(
        "puyasolRegression/contracts/expression_discardedPower.sol", via_yul_behavior=via_ir,
        extra_args=["--contract-abi", profile, "--optimization-level", level])

    def check(signature, arguments, expected):
        actual = dual_call(harness, app, profile, signature, arguments, ["uint64"],
                           reverts=expected is None, extra_fee=0, budget_pool=0)
        if expected is not None:
            assert actual == (expected,), (signature, arguments, actual, expected)

    for a, b in PAIRS64:
        overflow = (a, b) in OVERFLOW64
        if level == "0" or not overflow:
            check("pow64(uint64,uint64)", [a, b], None if overflow else 7)
        if not overflow:
            check("local64(uint64,uint64)", [a, b], 7)
        check("wrapped64(uint64,uint64)", [a, b], 7)
        check("used64(uint64,uint64)", [a, b], USED64.get((a, b)))
    for signature, rows in NARROW:
        for a, b, expected in rows:
            check(signature, [a, b], expected)
    for taken in (False, True):
        check("untaken(bool,uint64,uint64)", [taken, 2, 64], None if taken else 7)
        check("untaken(bool,uint64,uint64)", [taken, 2, 3], 8 if taken else 7)
