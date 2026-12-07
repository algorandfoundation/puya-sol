"""A precompile runs only when its address is a compile-time constant. Held in a variable it is an application id
of 255 or less, which the AVM refuses to look up: the transaction fails with `unavailable App N`, where the EVM
runs the precompile. Measured on solc 0.8.38 + py-evm, via-IR: `staticVariable(address(2), "abc")` returns
(true, sha256("abc")) and `staticVariable(address(4), "abc")` returns (true, "abc")."""
import hashlib

import pytest
from framework.dual import dual_call

SOURCE = "puyasolRegression/contracts/precompile_address_in_variable.sol"
FLAGS = ["--allow-divergence", "low-level-call-outcome", "--allow-divergence", "staticcall",
         "--allow-divergence", "address-balance-units"]


@pytest.mark.parametrize("profile", ["arc4", "evm"])
def test_precompile_address_in_variable(harness, profile):
    app = harness.deploy(harness.compile(SOURCE, extra_args=["--contract-abi", profile, *FLAGS]),
                         "PrecompileAddressInVariable")
    # The literal address runs the precompile.
    assert dual_call(harness, app, profile, "literal(bytes)", [b"abc"], ["bool", "bytes"]) == (
        1, hashlib.sha256(b"abc").digest())
    for number in (2, 4, 255):
        address = bytes(31 if profile == "arc4" else 19) + bytes([number])
        for signature, arguments in (("staticVariable(address,bytes)", [address, b"abc"]),
                                     ("callVariable(address,bytes)", [address, b"abc"]),
                                     ("balanceVariable(address)", [address])):
            result = dual_call(harness, app, profile, signature, arguments, raw=True, reverts="references")
            assert f"unavailable App {number}" in result.fail_message, (signature, number, result.fail_message)
