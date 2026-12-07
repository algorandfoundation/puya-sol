"""Yul `f.address := v` on an external function pointer, in both ABI profiles: an application's address or zero is
stored, as solc 0.8.37 on py-evm gives; a word that names no application reverts, where the EVM keeps it (solc:
`false` from the last two calls), instead of being cut to its low 64 bits. The address is the whole word in the
ARC4 profile (docs/src/content/docs/evm/address-words-arc4.md), so bits above 160 revert there; the EVM profile
sees its low 160 bits, as solc does."""
import pytest

from framework.dual import invoke
from framework.revert import Check


@pytest.mark.parametrize("via_ir", [False, True], ids=["legacy", "via-ir"])
@pytest.mark.parametrize("profile", ["arc4", "evm"])
def test_yul_function_pointer_address(harness, via_ir, profile):
    app = harness.compile_and_deploy("puyasolRegression/contracts/yul_function_pointer_address.sol",
                                     "YulFunctionPointerAddress", via_yul_behavior=via_ir,
                                     extra_args=["--contract-abi", profile])
    assert invoke(harness, app, profile, "selfAddress()", returns=["bool", "uint256"]) == (True, 7)
    assert invoke(harness, app, profile, "readBackInAssembly()", returns=["bool"]) == (True,)
    assert invoke(harness, app, profile, "zeroAddress()", returns=["bool"]) == (True,)
    if profile == "evm":
        assert invoke(harness, app, profile, "bitsAboveTheAddress()", returns=["bool", "uint256"]) == (True, 7)
    else:
        invoke(harness, app, profile, "bitsAboveTheAddress()", returns=["bool", "uint256"], reverts=Check('function pointer target is not an application address'))
    for signature in ("notAnApplication()", "addressOutsideTheIdRange()"):
        invoke(harness, app, profile, signature, returns=["bool"], reverts=Check('function pointer target is not an application address'))
