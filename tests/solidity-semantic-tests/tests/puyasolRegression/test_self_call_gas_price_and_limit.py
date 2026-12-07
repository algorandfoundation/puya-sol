"""tx.gasprice and block.gaslimit read in a function the contract calls on itself are the transaction's, the same
values the caller reads: `this.gp() == tx.gasprice` and `this.gl() == block.gaslimit` are true on the EVM.
Expectations: solc 0.8.38 on an EVM. Here the self-call's copy reads its own inner call's values (documented)."""
import pytest

from framework.dual import compile_app
from framework.evm import evm_call

BOOL = ("bool",)

SELF_CALL_GAS_PRICE_AND_LIMIT = (  # signature, arguments, result types, results
    ("sameGasPrice()", (), BOOL, (True,)),
    ("sameGasLimit()", (), BOOL, (True,)),
)


@pytest.mark.xfail(strict=True, reason="by design (docs/src/content/docs/evm/other-entries.md, self-calls): the copy "
                   "reads its inner call's Fee (0) and GroupSize x 700 (700)", raises=AssertionError)
def test_self_call_gas_price_and_limit(harness):
    artifact = compile_app(harness, "evm/self_call_gas_price_and_limit", True, "evm")
    app = harness.deploy(artifact, "SelfCallGasPriceAndLimit")
    wrong = []
    for sig, args, kinds, values in SELF_CALL_GAS_PRICE_AND_LIMIT:
        try:
            got = evm_call(harness, app, sig, args, kinds, extra_fee=120_000)
        except Exception as error:  # the harness raises on another outcome than the row's
            got = f"{type(error).__name__}: {error}"[:300]
        if got != values:
            wrong.append((sig, args, got, values))
    assert not wrong, (len(wrong), wrong[:20])
