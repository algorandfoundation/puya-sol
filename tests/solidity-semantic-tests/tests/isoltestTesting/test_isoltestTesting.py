"""Tests for the isoltestTesting category."""

from framework import as_int, as_bytes, arc4_selector
from framework.evm import EVM, replay_expectation_lines, words
from framework.revert import RawRevert


def test_account(harness):
    """isoltestTesting/contracts/account.sol — EVM-only test that switches
    `account: N` between calls to vary msg.sender. On AVM all calls come
    from the same test runner; just verify who_am_i() returns it consistently.
    """
    app = harness.compile_and_deploy("isoltestTesting/contracts/account.sol")
    for _ in range(13):
        r = harness.call(app, "who_am_i()")
        assert r.abi_return == harness.localnet.account.address

def test_balance_other_contract(harness):
    """`payable(address(0xffffffffffff)).transfer(500)`: the address has no code (application
    2^48 - 1 does not exist), so as on solc the value goes to its account, the application's
    derived address."""
    import os
    from algosdk.logic import get_application_address
    from algosdk.transaction import PaymentTxn, wait_for_confirmation
    localnet = harness.localnet
    algod = localnet.algod
    target = get_application_address(2**48 - 1)
    # Fund the target to its min balance first: 500 alone cannot open an account, and the deploy's
    # min-balance top-up would otherwise be counted as the transfer.
    if (missing := 100_000 - algod.account_info(target)["amount"]) > 0:
        pay = PaymentTxn(localnet.account.address, localnet.suggested_params(), target, missing, note=os.urandom(8))
        wait_for_confirmation(algod, algod.send_transaction(pay.sign(localnet.account.private_key)), 4)
    before = algod.account_info(target)["amount"]
    harness.compile_and_deploy('isoltestTesting/contracts/balance_other_contract.sol')
    assert algod.account_info(target)["amount"] - before == 500

def test_balance_with_balance(harness):
    app = harness.compile_and_deploy("isoltestTesting/contracts/balance_with_balance.sol", fund_wei=1000)
    # constructor-only test — deployment succeeding is the assertion

def test_balance_with_balance2(harness):
    """isoltestTesting/contracts/balance_with_balance2.sol — ctor funded
    with 1 ether (10^18 microalgos) is more than the test account holds; use 1k."""
    app = harness.compile_and_deploy("isoltestTesting/contracts/balance_with_balance2.sol", fund_wei=1000)

def test_balance_without_balance(harness):
    app = harness.compile_and_deploy("isoltestTesting/contracts/balance_without_balance.sol")
    # no assertions in source — deployment succeeding is the assertion

def test_builtins(harness):
    app = harness.compile_and_deploy("isoltestTesting/contracts/builtins.sol")
    # no assertions in source — deployment succeeding is the assertion

def test_effects(harness):
    app = harness.compile_and_deploy("isoltestTesting/contracts/effects.sol")
    # no assertions in source — deployment succeeding is the assertion

def test_empty_contract(harness):
    app = harness.compile_and_deploy("isoltestTesting/contracts/empty_contract.sol")
    # i_am_not_there() -> FAILURE (allowNonExistingFunctions)
    harness.call_raw(app, arc4_selector("i_am_not_there()"), expect_revert=RawRevert(b""))

def test_format_raw_string_with_control_chars(harness):
    app = harness.compile_and_deploy("isoltestTesting/contracts/format_raw_string_with_control_chars.sol")
    # f(string): 0x20, 16, "\xf0\x9f\x98\x83\xf0\x9f\x98\x83\xf0\x9f\x98\x83\xf0\x9f\x98\x83" -> 0x20, 16, "\xf0\x9f\x98\x83\xf0\x9f\x98\x83\xf0\x9f\x98\x83\xf0\x9f\x98\x83" # Input/Output: "😃😃😃😃" #
    r = harness.call(app, "f(string)", '😃😃😃😃')
    assert as_bytes(r.abi_return) == b"\xf0\x9f\x98\x83" * 4

def test_isoltestFormatting(harness):
    app = harness.compile_and_deploy("isoltestTesting/contracts/isoltestFormatting.sol")
    # f() -> 4, 11, 0x0111, 0x333333, 2222222222222222222
    r = harness.call(app, "f()")
    assert [as_int(x) for x in r.abi_return] == [4, 11, 0x0111, 0x333333, 2222222222222222222]
    # g() -> 0x10, 0x0100, 0x0101, 0x333333, 2222222222222222222
    r = harness.call(app, "g()")
    assert [as_int(x) for x in r.abi_return] == [0x10, 0x0100, 0x0101, 0x333333, 2222222222222222222]

def test_precompiles_ignoring_trailing_input(harness):
    """isoltestTesting/contracts/precompiles_ignoring_trailing_input.sol —
    Each method returns `bytes memory` from the precompile call result: the
    recovered address and the curve points, also with words after the arguments."""
    app = harness.compile_and_deploy("isoltestTesting/contracts/precompiles_ignoring_trailing_input.sol")
    h = 0x18c547e4f7b0f325ad1e56f57e26c745b09a3e503d86e00e5255ff7f715d3d1c
    r1 = 0x73b1693892219d736caba55bdb67216e485557ea6b6af75f37096c9aa6a5a75f
    r2 = 0xeeb940b1d03b21e36b0e47e79769f095fe2ab855bd91e3a38756b7d75a9c4549
    signer = 966588469268559010541288244128342317224451555083
    doubled = (1368015179489954701390400359078579693043519447331113978918064868415326638035,
               9918110051302171585080402603319702774565515993150576347155970296011118125764)
    assert bytes(harness.call(app, "ecRecover(uint256[4])", [h, 28, r1, r2]).abi_return) == words(signer)
    assert bytes(harness.call(app, "ecAdd(uint256[4])", [1, 2, 1, 2]).abi_return) == words(*doubled)
    assert bytes(harness.call(app, "ecMul(uint256[3])", [1, 2, 2]).abi_return) == words(*doubled)
    # Every expectation line with solc's calldata, under the EVM ABI: the words after the arguments have no
    # ARC-4 form.
    evm = harness.compile_and_deploy(
        "isoltestTesting/contracts/precompiles_ignoring_trailing_input.sol", extra_args=EVM)
    replay_expectation_lines(harness, evm, [
        ("ecRecover(uint256[4])", (0x18c547e4f7b0f325ad1e56f57e26c745b09a3e503d86e00e5255ff7f715d3d1c,
         0x000000000000000000000000000000000000000000000000000000000000001c,
         0x73b1693892219d736caba55bdb67216e485557ea6b6af75f37096c9aa6a5a75f,
         0xeeb940b1d03b21e36b0e47e79769f095fe2ab855bd91e3a38756b7d75a9c4549), (0x20, 0x20,
         966588469268559010541288244128342317224451555083)),
        ("ecRecover(uint256[4])", (0x18c547e4f7b0f325ad1e56f57e26c745b09a3e503d86e00e5255ff7f715d3d1c,
         0x000000000000000000000000000000000000000000000000000000000000001c,
         0x73b1693892219d736caba55bdb67216e485557ea6b6af75f37096c9aa6a5a75f,
         0xeeb940b1d03b21e36b0e47e79769f095fe2ab855bd91e3a38756b7d75a9c4549, 0x01, 0x02, 0x03), (0x20, 0x20,
         966588469268559010541288244128342317224451555083)),
        ("ecAdd(uint256[4])", (0x01, 0x02, 0x01, 0x02), (0x20, 0x40,
         1368015179489954701390400359078579693043519447331113978918064868415326638035,
         9918110051302171585080402603319702774565515993150576347155970296011118125764)),
        ("ecAdd(uint256[4])", (0x01, 0x02, 0x01, 0x02, 0x01), (0x20, 0x40,
         1368015179489954701390400359078579693043519447331113978918064868415326638035,
         9918110051302171585080402603319702774565515993150576347155970296011118125764)),
        ("ecAdd(uint256[4])", (0x01, 0x02, 0x01, 0x02, 0x01, 0x02), (0x20, 0x40,
         1368015179489954701390400359078579693043519447331113978918064868415326638035,
         9918110051302171585080402603319702774565515993150576347155970296011118125764)),
        ("ecAdd(uint256[4])", (0x01, 0x02, 0x01, 0x02, 0x01, 0x02, 0x03), (0x20, 0x40,
         1368015179489954701390400359078579693043519447331113978918064868415326638035,
         9918110051302171585080402603319702774565515993150576347155970296011118125764)),
        ("ecMul(uint256[3])", (0x01, 0x02, 0x02), (0x20, 0x40,
         1368015179489954701390400359078579693043519447331113978918064868415326638035,
         9918110051302171585080402603319702774565515993150576347155970296011118125764)),
        ("ecMul(uint256[3])", (0x01, 0x02, 0x02, 0x01), (0x20, 0x40,
         1368015179489954701390400359078579693043519447331113978918064868415326638035,
         9918110051302171585080402603319702774565515993150576347155970296011118125764)),
        ("ecMul(uint256[3])", (0x01, 0x02, 0x02, 0x01, 0x02), (0x20, 0x40,
         1368015179489954701390400359078579693043519447331113978918064868415326638035,
         9918110051302171585080402603319702774565515993150576347155970296011118125764)),
        ("ecMul(uint256[3])", (0x01, 0x02, 0x02, 0x01, 0x02, 0x03), (0x20, 0x40,
         1368015179489954701390400359078579693043519447331113978918064868415326638035,
         9918110051302171585080402603319702774565515993150576347155970296011118125764)),
    ], extra_fee=100_000, budget_pool=12)
