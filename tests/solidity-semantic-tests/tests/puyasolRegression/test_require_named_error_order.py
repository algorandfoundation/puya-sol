"""Named custom-error arguments encode in declaration order in `require` and `revert`. Expectations:
legacy and via-IR solc 0.8.37 on py-evm (0.8.34 via-IR used call-site order for `require`)."""
import pytest
from framework.revert import Check

SOURCE = "puyasolRegression/contracts/require_named_error_order.sol"
ARGS = (1).to_bytes(32, "big") + (2).to_bytes(32, "big")


@pytest.mark.parametrize("codegen", ["via-ir", "legacy"])
def test_declaration_order(harness, codegen):
    app = harness.deploy(harness.compile(SOURCE, extra_args=["--codegen", codegen]), "RequireNamedErrorOrder")
    payloads = []
    for signature, args in (("named(bool)", (False,)), ("positional(bool)", (False,)), ("reverted()", ())):
        result = harness.call(app, signature, *args, expect_revert=Check('E'))
        assert result.reverted and result.revert_data[4:] == ARGS, signature
        payloads.append(result.revert_data)
    assert len(set(payloads)) == 1
    harness.call(app, "named(bool)", True)
