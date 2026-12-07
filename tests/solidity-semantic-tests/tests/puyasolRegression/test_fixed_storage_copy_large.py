"""Large fixed storage-array copies (a page run at a time from 48 slots) copy as solc's do (solc 0.8.37 on py-evm, legacy and
via-IR alike): whole words, a packed type's words without their unused bytes, the final partial word; an array
over 2**64 - 1 elements reverts (solc: Panic 0x41, empty here); with the base slot a constant or a hash
(mapping values, a storage pointer)."""
import pytest

from framework.dual import invoke
from framework.values import evm_selector
from framework.revert import Check


@pytest.mark.parametrize("via_ir", [False, True], ids=["legacy", "via-ir"])
def test_fixed_storage_copy_large(harness, via_ir):
    artifacts = harness.compile("puyasolRegression/contracts/evm/fixed_storage_copy_large.sol",
                                via_yul_behavior=via_ir, extra_args=["--contract-abi", "evm"])
    app = harness.deploy(artifacts, "FixedStorageCopyLarge")
    call = dict(extra_fee=1_000_000, budget_pool=16)
    words = harness.call_raw(app, evm_selector("copyWords()"), extra_args=(b"",), **call)
    assert words.logs[-1][4:] == b"".join(v.to_bytes(32, "big") for v in (1, 0, 2, 3))
    assert invoke(harness, app, "evm", "copyBytes()", returns=["uint8"] * 4) == (1, 2, 3, 0)
    assert invoke(harness, app, "evm", "copyPacked()", returns=["uint24", "uint24", "uint24", "uint256"]) == (
        0x123456, 0xABCDEF, 7, 0)
    assert invoke(harness, app, "evm", "copyFull()", returns=["uint256"] * 2) == (0, 4)
    harness.call_raw(app, evm_selector("copyHuge()"), extra_args=(b"",),
                     expect_revert=Check("storage array copy too large"))
    hashed = harness.deploy(artifacts, "FixedStorageCopyHashed")
    assert invoke(harness, hashed, "evm", "copyMappingWords(uint256,uint256)", [1, 2], ["uint256"] * 3) == (1, 0, 3)
    assert invoke(harness, hashed, "evm", "copyMappingPacked(uint256,uint256)", [1, 2], ["uint24"] * 3) == (
        0x123456, 0, 7)
    assert invoke(harness, hashed, "evm", "copyThroughPointer(uint256,uint256)", [3, 4]) == (5,)
