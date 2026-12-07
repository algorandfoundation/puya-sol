"""Fixtures shared by the puyasolRegression tests (a test's own parametrize or fixture of the same name wins)."""
import pytest
from eth_abi import decode

from framework import as_bytes, as_int
from framework.dual import dual_call


@pytest.fixture(params=[False, True], ids=["legacy", "via-ir"])
def via_ir(request):
    return request.param


@pytest.fixture(params=["arc4", "evm"])
def profile(request):
    return request.param


def _members(kinds):
    """The members of the tuple type `(a,b,...)`, split at commas outside brackets and parentheses."""
    depth, start, out = 0, 0, []
    for index, char in enumerate(kinds):
        depth += (char in "([") - (char in ")]")
        if char == "," and depth == 0:
            out.append(kinds[start:index])
            start = index + 1
    return out + [kinds[start:]]


def _plain(kind, value):
    """A returned value as lists, ints, bytes and str, whichever profile decoded it."""
    if kind.endswith("]"):
        return [_plain(kind[:kind.rindex("[")], item) for item in value]
    if kind.startswith("("):
        return [_plain(member, item) for member, item in zip(_members(kind[1:-1]), value, strict=True)]
    if kind == "string":
        return value if isinstance(value, str) else as_bytes(value).decode()
    return as_bytes(value) if kind == "bytes" else as_int(value)


@pytest.fixture
def call_values(harness, profile):
    """`call_values(app, sig, args, kinds)`: call `sig` under the ABI profile and return its results, of ABI types
    `kinds`, as lists, ints, bytes and str (a bool is 0 or 1, a fixed-size byte string its big-endian integer)."""
    def call(app, sig, args, kinds):
        parameters = sig[sig.index("(") + 1:-1]
        result = dual_call(harness, app, profile, sig, args, raw=True, types=_members(parameters) if parameters else [])
        values = (decode(list(kinds), result.logs[-1][4:]) if profile == "evm"
                  else result.abi_return if len(kinds) > 1 else [result.abi_return])
        return [_plain(kind, value) for kind, value in zip(kinds, values, strict=True)]
    return call
