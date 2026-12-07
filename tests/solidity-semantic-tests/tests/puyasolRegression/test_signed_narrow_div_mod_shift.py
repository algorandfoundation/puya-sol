"""Signed `/`, `%` and `>>` of at most 64 bits (uint64 arithmetic on the sign-extended carriers) over the edge values of
int8, int40 and int64: run-time and constant operands, checked and unchecked, compound assignments; checked MIN / -1
reverts. The expected values are Solidity's semantics (truncating division, the remainder takes the dividend's sign,
arithmetic shift, wrapping at N bits), which solc 0.8.37 on py-evm reproduces for every case here."""
import pytest
from eth_abi import decode, encode

from framework.evm import RETURN_PREFIX
from framework.values import evm_selector
from framework.revert import Panic

WIDTHS = (8, 40, 64)
FEES = dict(extra_fee=300_000, budget_pool=16)
# Calls are chunked to fit the AVM's 1 KB of logs per call (the EVM-ABI return is 32 bytes a value).
DIVMOD_CHUNK, SAR_CHUNK = 8, 24


def values(n):
    lo, hi = -(1 << (n - 1)), (1 << (n - 1)) - 1
    return [lo, lo + 1, -(1 << (n - 2)), -3, -2, -1, 0, 1, 2, 3, hi - 1, hi]


def amounts(n):
    return [0, 1, 2, n - 2, n - 1, n, n + 1, 63, 64, 65, 255, 256, 1 << 64, (1 << 256) - 1]


def sdiv(a, b):
    q = abs(a) // abs(b)
    return -q if (a < 0) != (b < 0) else q


def smod(a, b):
    r = abs(a) % abs(b)
    return -r if a < 0 else r


def wrap(v, n):
    v &= (1 << n) - 1
    return v - (1 << n) if v >> (n - 1) else v


def call(harness, app, signature, args, returns, reverts=None):
    """`reverts`: what the call must fail on (framework.revert)."""
    types = signature[signature.index("(") + 1:-1].split(",") if not signature.endswith("()") else []
    result = harness.call_raw(app, evm_selector(signature), extra_args=(encode(types, args),),
                              expect_revert=reverts or False, **FEES)
    if reverts:
        return None
    assert not result.reverted, (signature, result.fail_message[:300])
    assert result.logs and result.logs[-1][:4] == RETURN_PREFIX
    return decode(returns, result.logs[-1][4:])


@pytest.mark.parametrize("via_ir", [False, True], ids=["legacy", "via-ir"])
def test_signed_narrow_div_mod_shift(harness, via_ir):
    app = harness.compile_and_deploy("puyasolRegression/contracts/evm/signed_narrow_div_mod_shift.sol",
                                     "SignedNarrowDivModShift", via_yul_behavior=via_ir,
                                     extra_args=["--contract-abi", "evm"])
    for n in WIDTHS:
        t = f"int{n}"
        lo = -(1 << (n - 1))
        pairs = [(a, b) for a in values(n) for b in values(n) if b]
        for chunk in (pairs[i:i + DIVMOD_CHUNK] for i in range(0, len(pairs), DIVMOD_CHUNK)):
            a, b = [x for x, _ in chunk], [y for _, y in chunk]
            q, r, w = call(harness, app, f"divMod{n}({t}[],{t}[])", [a, b], [f"{t}[]"] * 3)
            assert list(q) == [0 if (x == lo and y == -1) else sdiv(x, y) for x, y in chunk]
            assert list(r) == [smod(x, y) for x, y in chunk]
            assert list(w) == [wrap(sdiv(x, y), n) for x, y in chunk]
        shifts = [(a, s) for a in values(n) for s in amounts(n)]
        for chunk in (shifts[i:i + SAR_CHUNK] for i in range(0, len(shifts), SAR_CHUNK)):
            a, s = [x for x, _ in chunk], [y for _, y in chunk]
            (r,) = call(harness, app, f"sar{n}({t}[],uint256[])", [a, s], [f"{t}[]"])
            assert list(r) == [x >> min(y, 1024) for x, y in chunk]
        for a in values(n):
            (r,) = call(harness, app, f"constants{n}({t})", [a], [f"{t}[8]"])
            assert list(r) == [sdiv(a, 2), sdiv(a, -3), smod(a, 3), smod(a, -1),
                               a >> 1, a >> (n - 1), a >> n, a >> 300]
    for a, b, s in [(-7, 2, 1), (7, -2, 3), (-(1 << 39), 3, 39), (-1, (1 << 39) - 1, 200)]:
        assert call(harness, app, "compound(int40,int40,uint8)", [a, b, s], ["int40"] * 3) == (
            sdiv(a, b), smod(a, b), a >> s)
    assert call(harness, app, "negateByMinusOne8(int8)", [5], ["int8"]) == (-5,)
    call(harness, app, "negateByMinusOne8(int8)", [-128], ["int8"], reverts=Panic(0x11))
    call(harness, app, "divide8(int8,int8)", [-128, -1], ["int8"], reverts=Panic(0x11))
    call(harness, app, "divide64(int64,int64)", [-(1 << 63), -1], ["int64"], reverts=Panic(0x11))
    assert call(harness, app, "wrapDivide64(int64,int64)", [-(1 << 63), -1], ["int64"]) == (-(1 << 63),)
