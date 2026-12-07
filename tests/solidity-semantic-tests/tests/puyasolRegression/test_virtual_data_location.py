"""An external function overridden as public with memory parameters, named by selector."""

import pytest
from Crypto.Hash import keccak
from eth_abi import decode, encode

from framework import as_int

FIXTURE = "puyasolRegression/contracts/virtual_data_location.sol"


def call(harness, app, profile, signature, args, returns):
    """The decoded return tuple of `signature` in either ABI profile."""
    if profile == "arc4":
        result = harness.call(app, signature, *args).abi_return
        return tuple(result) if len(returns) > 1 else (result,)
    types = [t for t in signature[signature.index("(") + 1:-1].split(",") if t]
    selector = keccak.new(digest_bits=256, data=signature.encode()).digest()[:4]
    result = harness.call_raw(app, selector, extra_args=(encode(types, list(args)),))
    return tuple(decode(returns, result.logs[-1][4:]))


@pytest.mark.parametrize("profile", ["arc4", "evm"])
def test_virtual_data_location(harness, profile):
    app = harness.compile_and_deploy(FIXTURE, contract_name="VirtualDataLocation",
                                     extra_args=["--contract-abi", profile])
    first, base, own, marker = call(harness, app, profile, "selectors()", (),
                                    ["bytes4", "bytes4", "bytes4", "uint256"])
    # One function, one selector, however it is named; slot 0 holds `marker`.
    assert first == base == own
    if profile == "evm":
        assert bytes(first) == keccak.new(digest_bits=256, data=b"f(bytes)").digest()[:4]
    assert as_int(marker) == 41
    # Internal and external calls both run the public override.
    assert tuple(map(as_int, call(harness, app, profile, "callBoth(bytes)", (b"abc",),
                                  ["uint256", "uint256"]))) == (4, 4)
