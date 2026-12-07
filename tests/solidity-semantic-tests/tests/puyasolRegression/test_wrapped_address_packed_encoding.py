"""`abi.encodePacked` of an address has no 20-byte form under the ARC-4 profile, where an address is the 32-byte
account: a compile error, also for a user-defined value type over `address`, which encodes as what it wraps."""

import pytest

from framework.dual import compile_source

WRAPPED = """type Addr is address;
contract C { function f(Addr a) external pure returns (bytes memory) { return abi.encodePacked(a); } }"""
PLAIN = "contract C { function f(address a) external pure returns (bytes memory) { return abi.encodePacked(a); } }"
WRAPPED_NUMBER = """type Amount is uint64;
contract C { function f(Amount a) external pure returns (bytes memory) { return abi.encodePacked(a); } }"""


@pytest.mark.parametrize("source", [PLAIN, WRAPPED], ids=["address", "wrapped-address"])
def test_packed_address_is_an_error_under_arc4(tmp_path, source):
    result, roots, _ = compile_source(tmp_path, source)
    assert result.returncode != 0 and not roots
    assert "abi.encodePacked(address)" in result.stdout + result.stderr


@pytest.mark.parametrize("source,profile", [(PLAIN, "evm"), (WRAPPED, "evm"), (WRAPPED_NUMBER, "arc4")],
                         ids=["address-evm", "wrapped-address-evm", "wrapped-number-arc4"])
def test_packed_encoding_that_has_a_form_compiles(tmp_path, source, profile):
    result, _, _ = compile_source(tmp_path, source, extra=("--contract-abi", profile))
    assert result.returncode == 0, result.stdout + result.stderr
