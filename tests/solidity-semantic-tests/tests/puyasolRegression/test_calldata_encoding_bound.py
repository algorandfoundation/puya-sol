"""An encoding of calldata `bytes` is proven to fit one AVM value only by the consensus v42 limits: an application
argument holds up to 4,096 bytes, so one calldata value can fill an AVM value, and two parameters' values together
can exceed one. Expectations: legacy and via-IR solc 0.8.38 (1835d247) on py-evm (identical)."""

import pytest

from framework.dual import dual_call

ENCODED = ("uint256", "bytes1", "bytes1")
WITH_SELECTOR = ("uint256", "bytes1")


def data(length: int, last: int) -> bytes:
    return bytes((i * 7) % 251 for i in range(length - 1)) + bytes([last])


# ARC-4 carries each parameter in its own argument (4,094 bytes after the length prefix); the EVM profile carries
# the whole ABI body in one (a `bytes` parameter alone: 4,032 bytes).
CASES = {
    "arc4": [
        ("encoded(bytes)", (data(4090, 0xAB),), ENCODED, (4160, b"\xab", b"\x00")),
        ("withSelector(bytes)", (data(4090, 0xCD),), WITH_SELECTOR, (4164, b"\xcd")),
        ("packedPair(bytes,bytes)", (data(2100, 0x11), data(2100, 0x22)), ENCODED, (4200, b"\x11", b"\x22")),
    ],
    "evm": [
        ("encoded(bytes)", (data(4032, 0xAB),), ENCODED, (4096, b"\xab", b"\xab")),
        ("withSelector(bytes)", (data(4032, 0xCD),), WITH_SELECTOR, (4100, b"\xcd")),
        ("packedPair(bytes,bytes)", (data(1900, 0x11), data(1900, 0x22)), ENCODED, (3800, b"\x11", b"\x22")),
    ],
}


@pytest.mark.parametrize("via_ir", [False, True], ids=["legacy", "via-ir"])
@pytest.mark.parametrize("profile", ["arc4", "evm"])
def test_calldata_encoding_over_one_value(harness, via_ir, profile):
    artifacts = harness.compile("puyasolRegression/contracts/calldata_encoding_bound.sol", via_yul_behavior=via_ir,
                                extra_args=["--contract-abi", profile])
    app = harness.deploy(artifacts, "CalldataEncodingBound")
    got = [dual_call(harness, app, profile, sig, args, returns) for sig, args, returns, _ in CASES[profile]]
    assert got == [expected for *_, expected in CASES[profile]]
