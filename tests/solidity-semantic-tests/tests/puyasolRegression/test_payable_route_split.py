"""EVM profile: value sent to a non-payable route or a non-payable fallback reverts, a payable route and a payable
fallback accept it, whether the non-payable guard is shared (value-accepting routes dispatch ahead of it) or per
route (Solidity's payable semantics; solc rejects callvalue in a non-payable function's dispatch)."""
from eth_abi import decode

from framework.evm import RETURN_PREFIX
from framework.revert import Check
from framework.values import evm_selector

VALUE = 5_000
UNMATCHED = bytes.fromhex("12345678")


NOT_PAYABLE = Check("not payable")


def call(harness, app, selector, value=0, reverts=None):
    """`reverts`: what the call must fail on (framework.revert)."""
    result = harness.call_raw(app, selector, extra_args=(b"",), payment_wei=value, extra_fee=40_000,
                              expect_revert=reverts or False)
    if reverts:
        return None
    assert not result.reverted, (selector.hex(), result.fail_message[:300])
    returns = [log for log in result.logs if log[:4] == RETURN_PREFIX]
    return decode(["uint256"], returns[-1][4:])[0] if returns and len(returns[-1]) > 4 else None


def test_payable_route_split(harness):
    artifacts = harness.compile("puyasolRegression/contracts/evm/payable_route_split.sol",
                                extra_args=["--contract-abi", "evm"])
    for contract, fallback_payable, fallback_last in (
            ("PayableRouteSplit", False, 7), ("PayableRouteSplitPayableFallback", True, None),
            ("PayableRouteSplitReceive", False, 13)):
        app = harness.deploy(artifacts, contract, fund_wei=1_000_000)
        for name, expected in (("a()", 1), ("b()", 2), ("c()", 3)):
            assert call(harness, app, evm_selector(name)) == expected, (contract, name)
            call(harness, app, evm_selector(name), VALUE, reverts=NOT_PAYABLE)
        paid = call(harness, app, evm_selector("pay()"), VALUE)
        assert paid and paid > 0, (contract, paid)
        assert call(harness, app, evm_selector("last()")) == paid
        call(harness, app, evm_selector("last()"), VALUE, reverts=NOT_PAYABLE)
        if fallback_payable:
            call(harness, app, UNMATCHED, VALUE)
            assert call(harness, app, evm_selector("last()")) == paid + 1
        else:
            call(harness, app, UNMATCHED, VALUE, reverts=NOT_PAYABLE)
            call(harness, app, UNMATCHED)
            assert call(harness, app, evm_selector("last()")) == fallback_last
