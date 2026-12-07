"""Assembly that only reads memory: through ranges (YulReadOnlyMemoryRanges) typed fields stay on the aligned word
path; Yul words at any offset (YulReadOnlyMemoryWords) keep the cross-page helper. The array's data starts at 0xa0,
so offsets 3905..3935 straddle the 4096-byte memory page. Expected values: element i is (i + 1) * C mod 2**256, as
solc 0.8.37 on py-evm returns (legacy and via-IR)."""
import pytest

from framework.dual import invoke
from framework.values import keccak256

N = 130
C = 0x1F1E1D1C1B1A191817161514131211100F0E0D0C0B0A09080706050403020100
DATA = b"".join((((i + 1) * C) % (1 << 256)).to_bytes(32, "big") for i in range(N))
OFFSETS = (0, 1, 31, 3900, 3905, 3919, 3920, 3935, 3936, 4096)


@pytest.mark.parametrize("via_ir", [False, True], ids=["legacy", "via-ir"])
@pytest.mark.parametrize("profile", ["arc4", "evm"])
def test_yul_read_only_memory(harness, via_ir, profile):
    artifacts = harness.compile("puyasolRegression/contracts/yul_read_only_memory_words.sol",
                                via_yul_behavior=via_ir, extra_args=["--contract-abi", profile])
    for contract, signature, expected in (
            ("YulReadOnlyMemoryRanges", "hashAround(uint256,uint256)", lambda k: keccak256(DATA[k:k + 64])),
            ("YulReadOnlyMemoryWords", "wordAt(uint256,uint256)", lambda k: DATA[k:k + 32])):
        app = harness.deploy(artifacts, contract)
        for offset in OFFSETS:
            word, typed = invoke(harness, app, profile, signature, [N, offset], ["bytes32", "uint256"])
            assert bytes(word) == expected(offset), (contract, offset)
            assert typed == int.from_bytes(DATA[offset // 32 * 32:offset // 32 * 32 + 32], "big")
