"""An application has one Solidity address, 24 zero bytes ++ its id.

`address(this)`, `this`, stored contract values and msg.sender of an
application caller all use it. Expectations measured on solc 0.8.34 + py-evm
(legacy and via-IR agree).
"""
import pytest
from algosdk.encoding import decode_address
from algosdk.logic import get_application_address
from framework import as_int
from framework.dual import compile_app, invoke

SOURCE = "application_address_identity"  # puyasolRegression/contracts/<SOURCE>.sol
PROFILES = pytest.mark.parametrize("profile", ["arc4", "evm"])


def app_word(app_id):
    return bytes(24) + app_id.to_bytes(8, "big")


@PROFILES
def test_self_identity(harness, profile):
    # EVM: (true, true), 9, true, true, true, true.
    app = harness.deploy(compile_app(harness, SOURCE, None, profile), "IdSelf", fund_wei=1_000_000)
    check = lambda sig, returns=("bool",): invoke(harness, app, profile, sig, (), returns)
    assert check("a1()", ["bool", "bool"]) == (True, True)
    assert check("a2()", ["uint256"]) == (9,)
    assert check("a4()") == (True,)
    assert check("fnAddr()") == (True,)
    assert check("stored()") == (True,)
    if profile == "evm":
        assert check("yulSelf()") == (True,)
        # EVM: both values are the contract's address.
        x, y = check("a3()", ["address", "address"])
        assert x == y and int(x, 16) == app.app_id


def test_arc4_getter_shows_app_id_form(harness):
    # ARC4 profile: the address of an application is 24 zero bytes ++ its id;
    # a client maps it to the escrow with get_application_address(id).
    app = harness.deploy(compile_app(harness, SOURCE, None, "arc4"), "IdSelf", fund_wei=1_000_000)
    me = decode_address(harness.call(app, "me()").abi_return)
    assert me == app_word(app.app_id)
    assert [decode_address(a) for a in harness.call(app, "a3()").abi_return] == [me, me]
    escrow = get_application_address(int.from_bytes(me[24:], "big"))
    assert escrow == get_application_address(app.app_id)


@PROFILES
def test_token_held_by_contract(harness, profile):
    # EVM: (5, 95), 5, 97. P received 5 under address(p) but spent from its
    # escrow; C's balance was keyed by its escrow when T's constructor ran.
    app = harness.deploy(compile_app(harness, SOURCE, None, profile), "IdMain", fund_wei=5_000_000,
                         postinit_inner_txns=8, extra_funding_microalgos=5_000_000)
    assert invoke(harness, app, profile, "step1()", (), ["uint256", "uint256"]) == (5, 95)
    assert invoke(harness, app, profile, "step2()") == (5,)
    assert invoke(harness, app, profile, "step3()") == (97,)


@PROFILES
def test_contract_values_round_trip(harness, profile):
    # EVM: (true, true), true, true, 2, 5, (true, false), true, true.
    app = harness.deploy(compile_app(harness, SOURCE, None, profile), "IdCmp", fund_wei=5_000_000,
                         postinit_inner_txns=4, extra_funding_microalgos=5_000_000)
    check = lambda sig, returns=("bool",): invoke(harness, app, profile, sig, (), returns)
    assert check("cmp1()", ["bool", "bool"]) == (True, True)
    assert check("cmp2()") == (True,)
    assert check("cmp3()") == (True,)
    assert check("callVia()", ["uint256"]) == (2,)
    assert check("mapKey()", ["uint256"]) == (5,)
    assert check("selfCmp()", ["bool", "bool"]) == (True, False)
    assert check("hashKey()") == (True,)
    assert check("arr()") == (True,)


@PROFILES
def test_app_sender_compares(harness, profile):
    # EVM: true, true, 1, 2. CCTP replaceMessage shape: msg.sender against an
    # address decoded from bytes32, a pinned msg.sender, a msg.sender key.
    app = harness.deploy(compile_app(harness, SOURCE, None, profile), "IdSend", fund_wei=5_000_000,
                         postinit_inner_txns=4, extra_funding_microalgos=5_000_000)
    check = lambda sig, returns=("bool",): invoke(harness, app, profile, sig, (), returns)
    assert check("viaWord()") == (True,)
    assert check("viaPinned()") == (True,)
    assert check("viaCredit()", ["uint256"]) == (1,)
    assert check("viaCredit()", ["uint256"]) == (2,)


def test_user_sender_unchanged(harness):
    # A user account's msg.sender is its own account.
    app = harness.deploy(compile_app(harness, SOURCE, None, "arc4"), "IdRecv")
    harness.call(app, "credit()")
    sender = decode_address(harness.localnet.account.address)
    assert as_int(harness.call(app, "credits(address)", sender).abi_return) == 1


def test_call_from_self_call_frame(harness):
    # EVM: (2, 0). The frame runs in a delegate copy that sends as this app.
    app = harness.deploy(compile_app(harness, SOURCE, None, "arc4"), "IdFramed", fund_wei=5_000_000,
                         postinit_inner_txns=4, extra_funding_microalgos=5_000_000)
    assert [as_int(v) for v in harness.call(app, "run()", extra_fee=60_000).abi_return] == [2, 0]
