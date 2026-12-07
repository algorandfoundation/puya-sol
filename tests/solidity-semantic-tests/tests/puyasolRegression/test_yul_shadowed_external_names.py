"""A Yul function parameter or return variable spelling a Solidity constant or state variable that the same block
reads: inside the Yul function the name is the Yul variable (solc's AsmAnalyzer resolves the innermost Yul
declaration first). Expected values: solc 0.8.37 on py-evm 0.12, legacy and via-IR alike."""
import pytest

EXPECTED = {
    "constantShadowedByParameter()": [2, 8],
    "constantShadowedByReturnVariable()": [3, 8],
    "constantAsArgumentOfShadowingParameter()": 90,
    "constantReadBesideShadowingFunctions()": 11008,
    "stateVariableShadowedByParameter()": [11, 5, 0],
    "stateVariableShadowedByReturnVariable()": [7, 5],
}


@pytest.mark.parametrize("via_ir", [False, True], ids=["legacy", "via-ir"])
def test_yul_declarations_shadow_solidity_names(harness, via_ir):
    app = harness.compile_and_deploy(
        "puyasolRegression/contracts/yul_shadowed_external_names.sol", "YulShadowedExternalNames",
        via_yul_behavior=via_ir)
    got = {sig: harness.call(app, sig).abi_return for sig in EXPECTED}
    assert {sig: list(v) if isinstance(v, (list, tuple)) else v for sig, v in got.items()} == EXPECTED
