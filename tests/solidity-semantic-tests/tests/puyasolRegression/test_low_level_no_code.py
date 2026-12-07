"""A low-level call to an address without code (an ordinary account, or an application id with no
application) succeeds with empty return data and moves any value, as solc's CALL does.
Measured on solc 0.8.35 + py-evm, legacy and via-IR: every row below returns (true, 0) and the
target's balance grows by the value; the Yul `call` returns 1 with returndatasize 0. In the EVM profile the
ordinary account E is paid at its xchain account A(E)."""
import pytest
from algosdk import encoding, logic
from framework.dual import dual_call
from framework.xchain import xchain_address

SOURCE = "puyasolRegression/contracts/low_level_no_code.sol"
MISSING_APP = (1 << 40) + 7
VALUE = 200_000


@pytest.mark.parametrize("profile", ["arc4", "evm"])
def test_low_level_call_to_no_code(harness, profile):
    flags = ["--contract-abi", profile, "--allow-divergence", "low-level-call-outcome",
             "--allow-divergence", "staticcall"]
    app = harness.deploy(harness.compile(SOURCE, extra_args=flags), "LowLevelNoCode", fund_wei=2_000_000)
    eoa = bytes([0x11]) * 32 if profile == "arc4" else bytes(12) + bytes([0x11]) * 20
    targets = {
        "missing app": (bytes(24) + MISSING_APP.to_bytes(8, "big"), logic.get_application_address(MISSING_APP)),
        "eoa": (eoa, encoding.encode_address(eoa) if profile == "arc4" else xchain_address(eoa[12:])),
    }
    algod = harness.localnet.algod
    for name, (address, account) in targets.items():
        argument = address if profile == "arc4" else address[12:]
        for fn, value in (("callData", 0), ("callData", VALUE), ("callEmpty", 0), ("callEmpty", VALUE),
                          ("callNoValue", 0), ("staticNoCode", 0), ("yulCall", 0), ("yulCall", VALUE)):
            before = algod.account_info(account)["amount"]
            returns = ["uint256", "uint256"] if fn == "yulCall" else ["bool", "uint256"]
            got = dual_call(harness, app, profile, f"{fn}(address)", [argument], returns, payment_wei=value)
            assert got == (1, 0), (name, fn, value, got)
            assert algod.account_info(account)["amount"] - before == value, (name, fn, value)
