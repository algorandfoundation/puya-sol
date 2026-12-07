"""--link-library and --delegate-routes: delegate copies for linked library
calls and for selector-routed (split) delegatecall targets. Expected values
are solc's (a DELEGATECALL to the linked library / to this contract)."""

from functools import partial

import pytest
from eth_abi import decode, encode
from framework.evm import evm_call
from framework.values import evm_selector
from framework.deploy import compile_programs
from framework.revert import ErrorString


EVM = ["--contract-abi", "evm", "--delegatable", "--delegate-calls"]


call = partial(evm_call, extra_fee=60_000, budget_pool=8)


def evm_address(account_bytes):
    return "0x" + account_bytes[-20:].hex()


def test_linked_library_calls(harness):
    artifacts = harness.compile("puyasolRegression/contracts/linked_library.sol",
                                extra_args=[*EVM, "--link-library", "Liq"])
    library = harness.deploy(artifacts, "Liq", fund_wei=20_000_000)
    pool = harness.deploy(artifacts, "Pool", fund_wei=20_000_000,
                          template_values={"TMPL_LIB_Liq": library.app_id})
    user = "0x" + "11" * 20
    call(harness, pool, "open(address,uint256,uint256)", [user, 1000, 900], ())
    assert call(harness, pool, "quote(uint256)", [100]) == (105,)
    assert call(harness, pool, "health(address)", [user]) == (90,)
    # Linked: Liq's code runs against Pool's storage, msg.sender is Pool's caller.
    assert call(harness, pool, "liquidate(address,uint256)", [user, 100], ("uint256", "uint256")) == (900, 105)
    debt, coll, by = call(harness, pool, "get(address)", [user], ("uint256", "uint256", "address"))
    assert (debt, coll) == (900, 795)
    assert by.lower() == "0x" + harness.evm_sender.hex()
    assert call(harness, pool, "historyAt(uint256)", [0], ("uint256", "uint256")) == (1, 100)
    assert call(harness, pool, "total()") == (900,)
    # The library's require reverts the whole call: nothing changed.
    call(harness, pool, "liquidate(address,uint256)", [user, 5000], reverts=ErrorString('too much'))
    assert call(harness, pool, "total()") == (900,)
    assert call(harness, pool, "lib()", (), ("uint256",)) == (library.app_id,)
    # The library app serves its pure functions directly.
    assert call(harness, library, "bonus(uint256,uint256)", [100, 500]) == (105,)
    # A storage reference INTO the mapping (a struct entry, not a state-variable
    # root) crosses the library ABI as its EVM slot.
    call(harness, pool, "addDebt(address,uint256)", [user, 40], ())
    assert call(harness, pool, "get(address)", [user], ("uint256", "uint256", "address"))[:2] == (940, 795)
    # A reference one word into a mapping value lands where Pool reads it; value
    # sent through a payable caller passes the library's non-payable function.
    assert call(harness, pool, "bump(uint256,uint256)", [7, 5]) == (5,)
    assert call(harness, pool, "bump(uint256,uint256)", [7, 3], payment_wei=1000) == (8,)
    assert call(harness, pool, "inner(uint256)", [7]) == (8,)


def test_linked_library_calls_arc4(harness):
    """The ARC-4 profile links the same way: the library app's ARC-4 routes take storage references as uint256 slots."""
    from framework import as_int
    from algosdk.encoding import encode_address
    artifacts = harness.compile("puyasolRegression/contracts/linked_library.sol",
                                extra_args=["--delegatable", "--delegate-calls", "--link-library", "Liq"])
    library = harness.deploy(artifacts, "Liq", fund_wei=20_000_000)
    pool = harness.deploy(artifacts, "Pool", fund_wei=20_000_000,
                          template_values={"TMPL_LIB_Liq": library.app_id})
    user = encode_address(b"\x11" * 32)

    def call(signature, *arguments, **options):
        return harness.call(pool, signature, *arguments, extra_fee=60_000, budget_pool=8, **options)

    call("open(address,uint256,uint256)void", user, 1000, 900)
    assert as_int(call("quote(uint256)uint256", 100).abi_return) == 105
    assert as_int(call("health(address)uint256", user).abi_return) == 90
    assert [as_int(v) for v in call("liquidate(address,uint256)(uint256,uint256)", user, 100).abi_return] == [900, 105]
    debt, coll, _ = call("get(address)(uint256,uint256,address)", user).abi_return
    assert (as_int(debt), as_int(coll)) == (900, 795)
    assert call("liquidate(address,uint256)(uint256,uint256)", user, 5000, expect_revert=ErrorString('too much')).reverted
    call("addDebt(address,uint256)void", user, 40)
    assert as_int(call("get(address)(uint256,uint256,address)", user).abi_return[0]) == 940
    assert as_int(call("bump(uint256,uint256)uint256", 7, 5).abi_return) == 5
    assert as_int(call("inner(uint256)uint256", 7).abi_return) == 5


def test_linked_library_needs_delegatable(harness):
    """A linked call runs a delegate copy of the library's app."""
    import pytest
    from framework.compile import CompileError
    for args in (["--link-library", "Liq"], ["--contract-abi", "evm", "--link-library", "Liq"]):
        with pytest.raises(CompileError, match="requires --delegatable"):
            harness.compile("puyasolRegression/contracts/linked_library.sol", extra_args=args)


def test_routed_multicall(harness):
    artifacts = harness.compile("puyasolRegression/contracts/routed_multicall.sol",
                                extra_args=[*EVM, "--delegate-routes"])
    alt = artifacts.by_contract["MultiAlt__runtime"]
    alt_program, _ = compile_programs(harness.localnet, alt)
    set_a = evm_selector("setA(uint256)")
    app = harness.deploy(artifacts, "Multi", fund_wei=20_000_000, delegate_programs={
        "$delegate:alt": alt_program, b"r" + set_a: b"__cp_$delegate:alt"})
    calls = [set_a + encode(["uint256"], [7]), evm_selector("setB(uint256)") + encode(["uint256"], [5])]
    (results,) = call(harness, app, "multicall(bytes[])", [calls], ("bytes[]",))
    # setA was routed to MultiAlt's program (10x), setB ran Multi's own.
    assert [decode(["uint256"], r)[0] for r in results] == [71, 7]
    assert call(harness, app, "a()") == (70,)
    assert call(harness, app, "b()") == (5,)
    (sender,) = call(harness, app, "lastSender()", (), ("address",))
    assert sender.lower() == "0x" + harness.evm_sender.hex()
    # A failing subcall reverts the multicall.
    call(harness, app, "multicall(bytes[])", [[calls[1], evm_selector("boom()")]], reverts=ErrorString('boom'))
    assert call(harness, app, "b()") == (5,)


@pytest.mark.needs_promotion("by reference fan(60) takes 53,833 opcodes (31,674 promoted), and its 241 inner transactions leave the group 15 of 256 to buy them with")
def test_reused_delegate_copies(harness):
    """--reuse-delegate-copies: 60 self-delegatecalls in one call. Creating and deleting a copy per call exceeds the
    group's 256 inner transactions; one kept copy (its id in the storage app's "__dlgc" ++ itob(code) ++ program
    box) does not, and later transactions reuse it."""
    import base64
    plain = harness.compile("puyasolRegression/contracts/routed_multicall.sol", extra_args=EVM)
    app = harness.deploy(plain, "Multi", fund_wei=20_000_000)
    call(harness, app, "fan(uint256)", [60], reverts="inner-transactions")

    reused = harness.compile("puyasolRegression/contracts/routed_multicall.sol",
                             extra_args=[*EVM, "--reuse-delegate-copies"])
    app = harness.deploy(reused, "Multi", fund_wei=20_000_000)
    assert call(harness, app, "fan(uint256)", [60]) == (sum(v + 2 for v in range(60)),)
    assert call(harness, app, "b()") == (59,)
    algod = harness.localnet.algod

    def recorded():
        """copy ids by slot (each slot: itob(copy) ++ needs ++ busy, free after every call)"""
        names = sorted(base64.b64decode(b["name"]) for b in algod.application_boxes(app.app_id)["boxes"])
        values = [base64.b64decode(algod.application_box_by_name(app.app_id, n)["value"])
                  for n in names if n.startswith(b"__dlgc") and n != b"__dlgcn"]
        assert all(v[9] == 0 for v in values), "a slot stayed busy"
        return [int.from_bytes(v[:8], "big") for v in values]
    copies = recorded()
    assert len(copies) == 1 and algod.application_info(copies[0])["id"] == copies[0]
    # a later transaction reuses the same copy
    assert call(harness, app, "fan(uint256)", [3]) == (2 + 3 + 4,)
    assert recorded() == copies
    # nested: multicall's copy is running when fan delegatecalls the same program again, so that call takes a
    # second slot (a running copy cannot be re-entered); both slots are free and reused afterwards
    nested = [evm_selector("fan(uint256)") + encode(["uint256"], [3])]
    (results,) = call(harness, app, "multicall(bytes[])", [nested], ("bytes[]",))
    assert decode(["uint256"], results[0])[0] == 2 + 3 + 4
    two = recorded()
    assert len(two) == 2 and two[0] == copies[0]
    (results,) = call(harness, app, "multicall(bytes[])", [nested], ("bytes[]",))
    assert recorded() == two


def test_routed_delegate_box_cannot_take_a_storage_slot_key_length(tmp_path):
    """Under --delegate-routes a published program's box is any name that starts with "__cp_$delegate", so a 32-byte
    name (a storage slot's key) is refused as it is for a child program's. Checked in the AWST: deployment tools,
    the harness's among them, never pass such a name, and after deployment the creator cannot send."""
    from pathlib import Path
    from framework.dual import compile_source
    source = (Path(__file__).parent / "contracts" / "routed_multicall.sol").read_text()
    result, roots, _ = compile_source(tmp_path, source, extra=(*EVM, "--delegate-routes",
                                                               "--allow-divergence", "low-level-call-outcome"))
    assert result.returncode == 0 and roots, result.stdout + result.stderr
    multi = next(root for root in roots if root.get("_type") == "Contract" and root.get("name") == "Multi")
    assert "__provisionChildProg key has a storage-slot length" in str(multi)
