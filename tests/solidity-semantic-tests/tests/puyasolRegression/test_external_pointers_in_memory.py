"""External function pointers of two different types read from EVM memory: struct fields, array elements, a nested
struct, a struct array, a copy, a tuple assignment, a struct passed to an internal function, `.address`. Results
are solc 0.8.38's on py-evm, the same under both of its code generators."""
import pytest

from framework.dual import dual_call

CALLS = (  # signature, arguments, returns, result
    ("fields(uint256)", (0,), ("uint256",), (4,)),
    ("fields(uint256)", (9,), ("uint256",), (103,)),
    ("elements(uint256)", (9,), ("uint256",), (104,)),
    ("nested(uint256)", (9,), ("uint256",), (211,)),
    ("copies(uint256)", (9,), ("uint256",), (107,)),
    ("passed(uint256)", (9,), ("uint256",), (103,)),
    ("addresses()", (), ("bool", "bool"), (True, True)),
)


@pytest.mark.parametrize("profile", ["arc4", "evm"])
def test_external_pointers_of_two_types_in_memory(harness, via_ir, profile):
    artifacts = harness.compile("puyasolRegression/contracts/external_pointers_in_memory.sol",
                                via_yul_behavior=via_ir, extra_args=["--contract-abi", profile])
    app = harness.deploy(artifacts, "Pointers", fund_wei=20_000_000)
    wrong = []
    for signature, arguments, returns, expected in CALLS:
        got = dual_call(harness, app, profile, signature, arguments, returns, extra_fee=60_000)
        if got != expected:
            wrong.append((signature, arguments, got, expected))
    assert not wrong
