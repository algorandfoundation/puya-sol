"""delegatecall emulation on LocalNet (`--delegatable`).

Logic (B) publishes its own program in its "__cp_$delegate" box. Caller (A)
is created by a fresh creator C, which is then rekeyed to A for good. A
delegatecall creates a transient copy of B (sent by C, so it shares A's
family and reaches A's boxes), hands C and A's escrow to the copy, runs it
against A's context, checks both authorities came back and deletes it. The
call checks that B was built with A's slot hash, not who holds B's creator.
"""
from __future__ import annotations

import base64
import os
import json
import subprocess
import sys
from pathlib import Path

import pytest

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "solidity-semantic-tests"))

from algosdk import abi, account, encoding, logic, transaction  # noqa: E402
from algosdk.transaction import wait_for_confirmation  # noqa: E402
from algosdk.v2client.models import SimulateRequest, SimulateRequestTransactionGroup  # noqa: E402
from Crypto.Hash import keccak  # noqa: E402

from framework.call import _collect_logs, _delegated_logs  # noqa: E402
from framework.avm_errors import failed_check as program_check, failing_program, register_artifact_checks  # noqa: E402
from framework.localnet import LocalNet  # noqa: E402
from framework.paths import COMPILER, PUYA  # noqa: E402

HERE = Path(__file__).resolve().parent
DELEGATE_BOX = b"__cp_$delegate"
SHA256_SLOTS = 4   # needs byte: the program derives hashed slots with sha256 (--storage-hash sha256)
BYTES = abi.ABIType.from_string("byte[]")


class Chain:
    def __init__(self, out: Path):
        self.net = LocalNet()
        self.algod = self.net.algod
        self.funder = self.net.account
        self.out = out
        self.extra: dict[str, int] = {}

    def params(self, fee: int | None = None):
        p = self.algod.suggested_params()
        if fee:
            p.flat_fee = True
            p.fee = fee
        return p

    def send(self, *signed_by):
        txns = [t for t, _ in signed_by]
        # A delegating program's exit deletes its transient index box "t" (TransientStorage): reference it.
        for t in txns:
            if isinstance(t, transaction.ApplicationCallTxn) and t.index and t.boxes is not None \
                    and len(t.boxes) + len(t.accounts or []) + len(t.foreign_apps or []) + len(t.foreign_assets or []) < 8:
                t.boxes.append(transaction.BoxReference(0, b"t"))
        if len(txns) > 1:
            transaction.assign_group_id(txns)
        signed = [t.sign(k) for t, k in signed_by]
        self.algod.send_transactions(signed)
        return wait_for_confirmation(self.algod, signed[-1].get_txid(), 4)

    def simulate(self, *txns):
        group = list(txns)
        if len(group) > 1:
            transaction.assign_group_id(group)
        req = SimulateRequest(txn_groups=[SimulateRequestTransactionGroup(
            txns=[transaction.SignedTransaction(t, None) for t in group])],
            allow_empty_signatures=True, allow_unnamed_resources=True)
        return self.algod.simulate_transactions(req)["txn-groups"][0]

    def new_account(self, algos: int):
        key, addr = account.generate_account()
        self.send((transaction.PaymentTxn(self.funder.address, self.params(), addr, algos * 1_000_000),
                   self.funder.private_key))
        return key, addr

    def program(self, name: str):
        return (self.out / f"{name}.approval.bin").read_bytes(), (self.out / f"{name}.clear.bin").read_bytes()

    def create(self, name: str, key, addr, note: bytes | None = None, args=None, accounts=None) -> int:
        approval, clear = self.program(name)
        schema = json.loads((self.out / f"{name}.arc56.json").read_text())["state"]["schema"]["global"]
        res = self.send((transaction.ApplicationCreateTxn(
            addr, self.params(), transaction.OnComplete.NoOpOC, approval, clear,
            transaction.StateSchema(schema["ints"], schema["bytes"]), transaction.StateSchema(0, 0),
            extra_pages=(len(approval) + len(clear) - 1) // 2048, note=note, app_args=args,
            accounts=accounts), key))
        return res["application-index"]

    def deploy(self, name: str, key, addr, args=None, accounts=None) -> int:
        app = self.create(name, key, addr, args=args, accounts=accounts)
        self.send((transaction.PaymentTxn(self.funder.address, self.params(),
                                          logic.get_application_address(app), 2_000_000), self.funder.private_key))
        return app

    def publish(self, app: int, name: str, key, addr, box: bytes = DELEGATE_BOX, program: str | None = None,
                approval: bytes | None = None) -> None:
        """Deployer step: copy a program (by default its own runtime-only
        program, what its delegate copies run) into one of its boxes."""
        if program is None:
            program = f"{name}__runtime" if (self.out / f"{name}__runtime.approval.teal").exists() else name
        if approval is None:
            approval, _ = self.program(program)
        m = abi.Method.from_signature("__provisionChildProg(byte[],uint64,uint64,byte[])void")
        for offset in range(0, len(approval), 1800):
            args = [m.get_selector(), BYTES.encode(box), len(approval).to_bytes(8, "big"),
                    offset.to_bytes(8, "big"), BYTES.encode(approval[offset:offset + 1800])]
            self.send((transaction.ApplicationNoOpTxn(addr, self.params(), app, app_args=args,
                                                      boxes=[(0, box), (0, b""), (0, b"")]), key))

    def auth(self, addr: str):
        return self.algod.account_info(addr).get("auth-addr")

    def balance(self, addr: str) -> int:
        return self.algod.account_info(addr)["amount"]

    def get(self, app: int, signature: str):
        m = abi.Method.from_signature(signature)
        g = self.simulate(transaction.ApplicationNoOpTxn(self.funder.address, self.params(), app,
                                                         app_args=[m.get_selector()]))
        tx = g["txn-results"][0]["txn-result"]
        assert "logs" in tx, g.get("failure-message")
        return m.returns.type.decode(base64.b64decode(tx["logs"][-1])[4:])


def calldata(signature: str, *words: int) -> bytes:
    k = keccak.new(digest_bits=256)
    k.update(signature.encode())
    return k.digest()[:4] + b"".join(w.to_bytes(32, "big") for w in words)


def app_word(app: int) -> int:
    """The Solidity address of an application: 24 zero bytes ++ its id."""
    return app


def compile_contracts(out: Path, *extra: str) -> None:
    compiled = subprocess.run(
        [str(COMPILER), "--source", str(HERE / "contracts" / "Delegation.sol"), "--output-dir", str(out),
         "--puya-path", str(PUYA), "--delegatable", "--delegate-calls", "--evm-calldata-routes", "--allow-divergence", "gasleft",
         "--allow-divergence", "low-level-call-outcome", *extra],
        capture_output=True, text=True, env={k: v for k, v in os.environ.items() if k != "PYTHONPATH"})
    assert compiled.returncode == 0, compiled.stdout + compiled.stderr


def deploy_frozen(chain: Chain, name: str, post_init: list | None = None, boxes: dict | None = None,
                  rekey: bool = True):
    """A delegatable app as deployed for real: a fresh creator (the app's only
    one, so its family is the app alone) creates it and publishes its program
    (and any child programs); then one group rekeys the creator to the app for
    good, after which nobody can publish another program (`rekey=False` leaves
    the key with the creator), and the designated deployer runs the constructor."""
    creator = chain.new_account(5)
    app = chain.deploy(name, *creator, accounts=[chain.funder.address])
    chain.publish(app, name, *creator)
    for box, program in (boxes or {}).items():
        chain.publish(app, name, *creator, box=box, program=program)
    group = [(transaction.PaymentTxn(creator[1], chain.params(), creator[1], 0,
                                     rekey_to=logic.get_application_address(app)), creator[0])] if rekey else []
    # A deferred constructor runs in __postInit; a contract with none has no route.
    arc56 = json.loads((chain.out / f"{name}.arc56.json").read_text())
    if post_init is None and any(m["name"] == "__postInit" for m in arc56["methods"]):
        post_init = ["__postInit()void"]
    if post_init:
        m = abi.Method.from_signature(post_init[0])
        group.append((transaction.ApplicationNoOpTxn(chain.funder.address, chain.params(), app,
                                                     app_args=[m.get_selector(), *post_init[1:]]),
                      chain.funder.private_key))
    if group:
        chain.send(*group)
    return app, creator


def make_caller(chain: Chain):
    """Caller app whose creator is rekeyed to it for good."""
    return deploy_frozen(chain, "Caller")


@pytest.fixture(scope="module")
def world(tmp_path_factory):
    out = tmp_path_factory.mktemp("delegatecall")
    compile_contracts(out)
    chain = Chain(out)
    target, _ = deploy_frozen(chain, "Logic")
    for name in ("PureLogic", "PayLogic", "Factory", "Guarded", "Pool", "Relay"):
        chain.extra[name], _ = deploy_frozen(chain, name)
    caller, creator = make_caller(chain)
    user = chain.new_account(2)
    return chain, target, caller, creator, user


def run(world, data: bytes, sender=None, value: int = 0, target=None, full=False):
    chain, default_target, caller, creator, user = world
    target = target or default_target
    sender = sender or user
    m = abi.Method.from_signature("run(address,byte[])byte[]")
    args = [m.get_selector(), bytes(24) + target.to_bytes(8, "big"), BYTES.encode(data)]
    txns = []
    if value:
        txns.append((transaction.PaymentTxn(sender[1], chain.params(),
                                            logic.get_application_address(caller), value), sender[0]))
    txns.append((transaction.ApplicationNoOpTxn(
        sender[1], chain.params(20_000), caller, app_args=args, foreign_apps=[target],
        accounts=[creator[1]],
        boxes=[(target, DELEGATE_BOX), (target, b""), (0, bytes(32)), (0, b"")]), sender[0]))
    res = chain.send(*txns)
    ret = bytes(m.returns.type.decode(base64.b64decode(res["logs"][-1])[4:]))
    return (ret, res) if full else ret


def inner_count(result) -> int:
    return sum(1 + inner_count(inner) for inner in result.get("inner-txns", []))


def published_needs(chain, app: int) -> int:
    """The authority bits of the delegate box's needs byte (bit 2 says the slot hash: SHA256_SLOTS)."""
    box = chain.algod.application_box_by_name(app, DELEGATE_BOX)
    return base64.b64decode(box["value"])[0] & 3


def authorities_returned(world) -> bool:
    chain, _, caller, creator, _ = world
    caller_address = logic.get_application_address(caller)
    return chain.auth(creator[1]) == caller_address and chain.auth(caller_address) is None


def test_storage_and_sender_are_the_callers(world):
    chain, target, caller, _, user = world
    before = chain.get(caller, "count()uint256")
    assert int.from_bytes(run(world, calldata("bump(uint256)", 7)), "big") == before + 7
    assert chain.get(caller, "count()uint256") == before + 7
    assert chain.get(target, "count()uint256") == 0
    assert chain.get(caller, "lastSender()address") == user[1]
    assert authorities_returned(world)


def test_msg_value_is_inherited(world):
    chain, _, caller, _, _ = world
    run(world, calldata("bump(uint256)", 1), value=12_345)
    assert chain.get(caller, "lastValue()uint256") == 12_345
    assert authorities_returned(world)


def test_payment_leaves_the_callers_escrow(world):
    chain, _, caller, _, _ = world
    payee = chain.new_account(1)
    escrow = logic.get_application_address(caller)
    before_escrow, before_payee = chain.balance(escrow), chain.balance(payee[1])
    run(world, calldata("pay(uint256)", 250_000), sender=payee)
    assert chain.balance(escrow) - before_escrow == -250_000
    assert chain.balance(payee[1]) - before_payee == 250_000 - 20_000  # minus the call's fee
    assert authorities_returned(world)


def test_nested_delegatecall_and_copies_are_deleted(world):
    chain, target, caller, creator, _ = world
    before = chain.get(caller, "count()uint256")
    ret = run(world, calldata("nested(address,uint256)", app_word(target), 100))
    assert int.from_bytes(ret, "big") == before + 100 + 1000
    assert chain.get(caller, "count()uint256") == before + 100
    assert chain.get(target, "count()uint256") == 0
    assert [a["id"] for a in chain.algod.account_info(creator[1]).get("created-apps", [])] == [caller]
    assert authorities_returned(world)


def test_immutables_come_from_the_code(world):
    chain, target, _, _, _ = world
    factor = chain.get(target, "factor()uint256")
    assert factor >= 2
    assert int.from_bytes(run(world, calldata("scaled(uint256)", 10)), "big") == 10 * factor


def test_txn_application_id_is_the_storage_apps(world):
    """Txn.applicationId() is the transaction's ApplicationID: Stamped's own id when it runs as itself; in a
    delegated call the storage application's transaction, so the caller's id, as Global.currentApplicationId()."""
    chain, _, caller, _, _ = world
    stamped, _ = deploy_frozen(chain, "Stamped")
    assert (chain.get(stamped, "createdAs()uint64"), chain.get(stamped, "createdId()uint64")) == (stamped, stamped)
    ret = run(world, calldata("ids()"), target=stamped)
    assert (int.from_bytes(ret[:32], "big"), int.from_bytes(ret[32:64], "big")) == (caller, caller)


def test_assembly_proxy_forwards_everything(world):
    chain, target, _, _, user = world
    proxy, creator = deploy_frozen(chain, "Proxy",
                                   post_init=["__postInit(address)void", bytes(24) + target.to_bytes(8, "big")])
    proxy_address = logic.get_application_address(proxy)
    res = chain.send((transaction.ApplicationNoOpTxn(
        user[1], chain.params(20_000), proxy, app_args=list(_split(calldata("bump(uint256)", 3))),
        foreign_apps=[target], accounts=[creator[1]],
        boxes=[(target, DELEGATE_BOX), (target, b""), (0, bytes(32)), (0, b"")]), user[0]))
    assert int.from_bytes(base64.b64decode(res["logs"][-1])[4:], "big") == 3
    assert chain.get(proxy, "count()uint256") == 3
    assert chain.get(proxy, "lastSender()address") == user[1]
    assert chain.auth(creator[1]) == proxy_address and chain.auth(proxy_address) is None


def test_external_self_call_is_a_real_call(world):
    chain, target, caller, creator, user = world
    m = abi.Method.from_signature("selfWho()(address,uint256,uint256)")
    before = chain.get(caller, "count()uint256")
    res = chain.send((transaction.ApplicationNoOpTxn(
        user[1], chain.params(20_000), caller, app_args=[m.get_selector()],
        foreign_apps=[caller], accounts=[creator[1]],
        boxes=[(0, DELEGATE_BOX), (0, b""), (0, bytes(32)), (0, b"")]), user[0]))
    sender, value, counted = m.returns.type.decode(base64.b64decode(res["logs"][-1])[4:])
    # msg.sender of `this.who()` is address(this): the compiler's address for
    # the application (24 zero bytes ++ app id), the identity calls resolve and proxies store.
    assert sender == encoding.encode_address(bytes(24) + caller.to_bytes(8, "big"))
    assert value == 7
    assert counted == before + 1
    assert authorities_returned(world)


def test_handoff_follows_the_published_needs(world):
    chain, target, caller, _, _ = world
    pure, pay = chain.extra["PureLogic"], chain.extra["PayLogic"]
    assert published_needs(chain, pure) == 0
    assert published_needs(chain, pay) == 1      # escrow
    assert published_needs(chain, target) == 3   # escrow + creator (Logic delegates)

    # create + call + delete; the copy holds nothing to give back.
    _, res = run(world, calldata("bump(uint256)", 1), target=pure, full=True)
    assert inner_count(res) == 3
    # + the payment and the escrow's rekey back.
    payee = chain.new_account(1)
    _, res = run(world, calldata("pay(uint256)", 1000), sender=payee, target=pay, full=True)
    assert inner_count(res) == 5
    # + the creator out and back.
    _, res = run(world, calldata("bump(uint256)", 1), target=target, full=True)
    assert inner_count(res) == 6
    assert authorities_returned(world)


def test_a_target_built_with_another_storage_hash_is_refused(world, tmp_path):
    """A copy works on its caller's storage, so both programs must derive mapping and array slots with the same
    hash: a caller built with keccak refuses a target built with --storage-hash sha256."""
    chain, _, _, _, _ = world
    compile_contracts(tmp_path, "--storage-hash", "sha256")
    others = Chain(tmp_path)
    target, _ = deploy_frozen(others, "PureLogic")
    needs = lambda app: base64.b64decode(chain.algod.application_box_by_name(app, DELEGATE_BOX)["value"])[0]
    assert needs(target) & SHA256_SLOTS and not needs(chain.extra["PureLogic"]) & SHA256_SLOTS
    with pytest.raises(Exception, match="assert failed") as refused:
        run(world, calldata("bump(uint256)", 1), target=target)
    assert failed_check(chain, str(refused.value)) == "delegatecall target was built with a different --storage-hash"


def test_the_targets_creator_is_not_checked(world):
    """A delegatecall runs a target's published program whoever holds its creator's key. Rekeying the creator to the
    target, after which nobody can publish another program, is the deployer's step and a verifier's check
    (docs: getting-started/deploying.md), not a condition of the call."""
    chain, _, caller, _, _ = world
    target, creator = deploy_frozen(chain, "PureLogic", rekey=False)
    assert chain.auth(creator[1]) is None
    before = chain.get(caller, "count()uint256")
    assert int.from_bytes(run(world, calldata("bump(uint256)", 3), target=target), "big") == before + 3


def test_a_delegatecall_back_into_a_contract_whose_creator_is_lent(world):
    """Caller delegatecalls Logic, whose copy holds Caller's creator for the call (Logic delegates); the copy calls
    Relay, and Relay delegatecalls Caller's own published program, `self()`. As on the EVM, it runs on Relay: the
    answer is Relay's address."""
    chain, target, caller, _, user = world
    relay = chain.extra["Relay"]
    m = abi.Method.from_signature("run(address,byte[])byte[]")
    data = calldata("throughRelay(address,address)", app_word(relay), app_word(caller))
    group = chain.simulate(transaction.ApplicationNoOpTxn(user[1], chain.params(40_000), caller, app_args=[
        m.get_selector(), bytes(24) + target.to_bytes(8, "big"), BYTES.encode(data)]))
    result = group["txn-results"][0]["txn-result"]
    assert "logs" in result, group.get("failure-message")
    returned = bytes(m.returns.type.decode(base64.b64decode(result["logs"][-1])[4:]))
    assert returned == bytes(24) + relay.to_bytes(8, "big")


def test_new_inside_a_delegatecall(world):
    chain, _, caller, _, _ = world
    factory = chain.extra["Factory"]
    # The child's creation funding (4 Algo) comes out of the caller's escrow.
    chain.send((transaction.PaymentTxn(chain.funder.address, chain.params(),
                                       logic.get_application_address(caller), 5_000_000), chain.funder.private_key))
    ret, res = run(world, calldata("spawn()"), target=factory, full=True)
    child = int.from_bytes(ret[-8:], "big")
    # Child never delegates: created the cheap way, by the caller's escrow;
    # its constructor ran for the caller, whose msg.sender is the caller's
    # application address (the copy names it in Applications).
    assert chain.algod.application_info(child)["params"]["creator"] == logic.get_application_address(caller)
    assert chain.get(child, "parent()address") == encoding.encode_address(bytes(24) + caller.to_bytes(8, "big"))


def test_new_inside_a_delegatecall_with_child_programs_in_boxes(tmp_path):
    # --delegatable-children: the child gets its own (ghost) creator, rekeyed
    # to it, and publishes its program, as a top-level deployment would.
    compile_contracts(tmp_path, "--child-programs-via-box", "--delegatable-children")
    chain = Chain(tmp_path)
    factory, _ = deploy_frozen(chain, "Factory", boxes={b"__cp_Child": "Child"})
    caller, creator = make_caller(chain)
    user = chain.new_account(2)
    chain.send((transaction.PaymentTxn(chain.funder.address, chain.params(),
                                       logic.get_application_address(caller), 5_000_000), chain.funder.private_key))
    m = abi.Method.from_signature("run(address,byte[])byte[]")
    # The published child program needs box I/O quota beyond one txn's 8
    # references: a second call in the group carries more empty box refs.
    quota = transaction.ApplicationNoOpTxn(user[1], chain.params(), caller,
        app_args=[abi.Method.from_signature("self()address").get_selector()], boxes=[(0, b"")] * 8)
    res = chain.send((quota, user[0]), (transaction.ApplicationNoOpTxn(
        user[1], chain.params(40_000), caller,
        app_args=[m.get_selector(), bytes(24) + factory.to_bytes(8, "big"), BYTES.encode(calldata("spawn()"))],
        foreign_apps=[factory], accounts=[creator[1]],
        boxes=[(factory, DELEGATE_BOX), (factory, b"__cp_Child"), (0, bytes(32)), (0, b"")]), user[0]))
    child = int.from_bytes(bytes(m.returns.type.decode(base64.b64decode(res["logs"][-1])[4:]))[-8:], "big")
    ghost = chain.algod.application_info(child)["params"]["creator"]
    assert chain.auth(ghost) == logic.get_application_address(child)
    assert published_needs(chain, child) == 0   # Child never delegates
    # The published child runs its constructor as itself: msg.sender is the caller's application address, as for
    # the embedded child above.
    assert chain.get(child, "parent()address") == encoding.encode_address(bytes(24) + caller.to_bytes(8, "big"))


def test_child_program_box_holds_what_the_creator_provisioned(tmp_path):
    # `new Child()` creates the program the creator provisioned in "__cp_Child", whichever it is; once the creator is
    # rekeyed to the application, nobody can provision it again (options.md, --child-programs-via-box).
    compile_contracts(tmp_path, "--child-programs-via-box")
    chain = Chain(tmp_path)
    user = chain.new_account(2)
    other = base64.b64decode(chain.algod.compile("#pragma version 13\nint 1\nreturn")["result"])
    spawn = abi.Method.from_signature("spawn()address")

    def factory(approval: bytes | None):
        creator = chain.new_account(5)
        app = chain.deploy("Factory", *creator, accounts=[chain.funder.address])
        chain.send((transaction.PaymentTxn(chain.funder.address, chain.params(),  # funds the child
                                           logic.get_application_address(app), 20_000_000), chain.funder.private_key))
        chain.publish(app, "Factory", *creator)
        chain.publish(app, "Factory", *creator, box=b"__cp_Child", program="Child", approval=approval)
        return app, creator

    def created(app: int) -> bytes:
        """The approval program of the child `spawn()` creates."""
        g = chain.simulate(transaction.ApplicationNoOpTxn(user[1], chain.params(20_000), app,
                                                          app_args=[spawn.get_selector()]))
        assert "failure-message" not in g, g.get("failure-message")
        inner = g["txn-results"][0]["txn-result"].get("inner-txns", [])
        [create] = [i["txn"]["txn"] for i in inner if i["txn"]["txn"].get("type") == "appl"
                    and not i["txn"]["txn"].get("apid")]
        return base64.b64decode(create["apap"])

    app, creator = factory(None)
    assert created(app) == chain.program("Child")[0]
    assert created(factory(other)[0]) == other
    chain.send((transaction.PaymentTxn(creator[1], chain.params(), creator[1], 0,
                                       rekey_to=logic.get_application_address(app)), creator[0]))
    with pytest.raises(Exception, match="authorized by"):
        chain.publish(app, "Factory", *creator, box=b"__cp_Child", program="Child")


FAMILY_WRITER_TEAL = """#pragma version 13
txn ApplicationID
bz done
txna ApplicationArgs 0
btoi
pushbytes "__cp_$delegate"
pushint 1
txna ApplicationArgs 1
app_box_replace
done:
pushint 1
return
"""


def test_a_target_that_makes_no_copies_keeps_other_family_writers_out(world):
    # Family box access is for the copies a program creates; PureLogic creates none, so an application its creator
    # made before the rekey cannot rewrite the program it publishes (which every delegatecall to it runs).
    chain, _, caller, _, _ = world
    creator = chain.new_account(5)
    target = chain.deploy("PureLogic", *creator, accounts=[chain.funder.address])
    chain.publish(target, "PureLogic", *creator)
    approval = base64.b64decode(chain.algod.compile(FAMILY_WRITER_TEAL)["result"])
    clear = base64.b64decode(chain.algod.compile("#pragma version 13\npushint 1\nreturn")["result"])
    writer = chain.send((transaction.ApplicationCreateTxn(
        creator[1], chain.params(), transaction.OnComplete.NoOpOC, approval, clear,
        transaction.StateSchema(0, 0), transaction.StateSchema(0, 0)), creator[0]))["application-index"]
    chain.send((transaction.PaymentTxn(creator[1], chain.params(), creator[1], 0,
                                       rekey_to=logic.get_application_address(target)), creator[0]))
    published = chain.algod.application_box_by_name(target, DELEGATE_BOX)["value"]
    with pytest.raises(Exception, match="logic eval error"):
        chain.send((transaction.ApplicationNoOpTxn(chain.funder.address, chain.params(), writer,
                                                   app_args=[target.to_bytes(8, "big"), b"\xff"],
                                                   foreign_apps=[target], boxes=[(target, DELEGATE_BOX)]),
                    chain.funder.private_key))
    assert chain.algod.application_box_by_name(target, DELEGATE_BOX)["value"] == published
    before = chain.get(caller, "count()uint256")
    assert int.from_bytes(run(world, calldata("bump(uint256)", 2), target=target), "big") == before + 2


def compile_role(out: Path, source: str, role: str) -> None:
    compiled = subprocess.run(
        [str(COMPILER), "--source", str(HERE / "contracts" / source), "--output-dir", str(out), "--puya-path",
         str(PUYA), role, "--evm-calldata-routes", "--allow-divergence", "low-level-call-outcome"],
        capture_output=True, text=True, env={k: v for k, v in os.environ.items() if k != "PYTHONPATH"})
    assert compiled.returncode == 0, compiled.stdout + compiled.stderr


def test_a_caller_and_a_target_built_each_with_its_own_role(tmp_path):
    # --delegatable makes a target, which publishes the runtime program its callers' copies run; --delegate-calls
    # makes a caller, which creates the copies and publishes nothing.
    compile_role(tmp_path / "target", "SplitTarget.sol", "--delegatable")
    compile_role(tmp_path / "caller", "SplitProxy.sol", "--delegate-calls")
    assert (tmp_path / "target" / "SplitTarget__runtime.approval.teal").exists()
    assert not (tmp_path / "caller" / "SplitProxy__runtime.approval.teal").exists()
    arc56 = json.loads((tmp_path / "caller" / "SplitProxy.arc56.json").read_text())
    assert "__provisionChildProg" not in [m["name"] for m in arc56["methods"]]
    targets = Chain(tmp_path / "target")
    target, _ = deploy_frozen(targets, "SplitTarget")
    callers = Chain(tmp_path / "caller")
    creator = callers.new_account(5)
    proxy = callers.deploy("SplitProxy", *creator, accounts=[callers.funder.address])
    callers.send((transaction.PaymentTxn(creator[1], callers.params(), creator[1], 0,
                                         rekey_to=logic.get_application_address(proxy)), creator[0]))
    world = (callers, target, proxy, creator, callers.new_account(2))
    assert int.from_bytes(run(world, calldata("bump(uint256)", 7)), "big") == 7
    assert callers.get(proxy, "count()uint256") == 7


def test_delegated_events_belong_to_the_caller(world):
    chain, _, _, _, user = world
    _, res = run(world, calldata("bump(uint256)", 3), full=True)
    events = _delegated_logs(res)
    assert len(events) == 1 and events[0][:4] != bytes.fromhex("151f7c75")
    # the caller's own logs hold only its return record; the harness view
    # places the copy's event before it
    collected = _collect_logs(type("R", (), {"tx_info": [res]})())
    assert collected[:-1] == events and collected[-1][:4] == bytes.fromhex("151f7c75")


def test_msg_sender_compares_to_a_stored_contract(world):
    chain, _, _, _, user = world
    guarded, pool = chain.extra["Guarded"], chain.extra["Pool"]
    m = abi.Method.from_signature("setPool(address)void")
    chain.send((transaction.ApplicationNoOpTxn(user[1], chain.params(), guarded, app_args=[
        m.get_selector(), bytes(24) + pool.to_bytes(8, "big")], boxes=[(0, bytes(32))]), user[0]))
    m = abi.Method.from_signature("poke(address)uint256")
    res = chain.send((transaction.ApplicationNoOpTxn(user[1], chain.params(10_000), pool, app_args=[
        m.get_selector(), bytes(24) + guarded.to_bytes(8, "big")], foreign_apps=[guarded],
        boxes=[(guarded, bytes(32))]), user[0]))
    assert m.returns.type.decode(base64.b64decode(res["logs"][-1])[4:]) == 1


def test_leftover_family_app_is_refused(world):
    """A creator that already made an app cannot create a delegatable one that creates copies, which share the
    creator's family; one that creates none keeps family access off and needs no fresh creator."""
    chain, _, _, _, _ = world
    creator = chain.new_account(5)
    chain.create("PureLogic", *creator)
    chain.create("PureLogic", *creator)
    with pytest.raises(Exception, match="assert failed") as refused:
        chain.create("Caller", *creator)
    program = (chain.out / "Caller.approval.bin").read_bytes()   # the refused create left no application
    assert failed_check(chain, str(refused.value), program) == "a delegatable app needs a fresh creator"


def failed_check(chain, message: str, program: bytes | None = None) -> str | None:
    """The message of the assert a program failed at: by the failing program's bytes (`program`, else the
    application's from the ledger), against the compiled programs and those assembled after substitution."""
    for arc56 in chain.out.glob("*.arc56.json"):
        register_artifact_checks(arc56)
    found = failing_program(message)
    if found and program is None:
        program = base64.b64decode(chain.algod.application_info(found[0])["params"]["approval-program"])
    return program_check(message, program)


def envelope(storage: int, code: int, sender: str) -> bytes:
    return (b"pdlg" + storage.to_bytes(8, "big") + code.to_bytes(8, "big") + encoding.decode_address(sender)
            + bytes(8) + bytes(8))


def test_envelope_to_a_live_contract_is_ignored(world):
    # The deployed program never runs as a copy, so it never reads an
    # envelope: the call is an ordinary one from the user (no borrowed context).
    chain, target, caller, _, user = world
    g = chain.simulate(transaction.ApplicationNoOpTxn(
        user[1], chain.params(), target, app_args=list(_split(calldata("bump(uint256)", 1))),
        note=envelope(caller, target, user[1]), foreign_apps=[caller]))
    assert not g.get("failure-message"), g.get("failure-message")


def test_attacker_copy_without_authority_is_rejected(world):
    # A copy made by an attacker from the published runtime program cannot
    # authenticate an envelope (not sent by the storage app, not its family).
    chain, target, caller, _, user = world
    fake = chain.create("Logic__runtime", *user, note=b"pdlg:new")
    g = chain.simulate(transaction.ApplicationNoOpTxn(
        user[1], chain.params(), fake, app_args=list(_split(calldata("bump(uint256)", 1))),
        note=envelope(caller, target, user[1]), foreign_apps=[caller]))
    assert failed_check(chain, g.get("failure-message") or "") == "delegated call must come from the storage app escrow"


def test_full_program_copy_rejects_ordinary_calls(tmp_path):
    """With --child-programs-via-box a contract created with `new` publishes one program, the full one, and its
    delegate copies run it: once created as a copy (marked __dlg) it takes only delegated calls, its creation and
    its deletion. An ordinary call must not run it as an unconstructed app."""
    compile_contracts(tmp_path, "--child-programs-via-box")
    chain = Chain(tmp_path)
    parent = abi.Method.from_signature("parent()address").get_selector()
    copy = chain.create("Child", *chain.new_account(5), note=b"pdlg:new")
    res = chain.simulate(transaction.ApplicationNoOpTxn(chain.funder.address, chain.params(), copy, app_args=[parent]))
    assert failed_check(chain, res.get("failure-message") or "") == "a delegate copy only takes delegated calls"


def test_self_calling_target_answers_every_method(tmp_path):
    """A self-calling contract built with --self-calls (not --delegatable) publishes its
    whole runtime program; a foreign delegatecall to a method it never calls
    itself reaches that method, not its fallback."""
    (tmp_path / "caller").mkdir()
    compile_contracts(tmp_path / "caller")
    out = tmp_path / "selfcaller"
    out.mkdir()
    compiled = subprocess.run(
        [str(COMPILER), "--source", str(HERE / "contracts" / "SelfCaller.sol"), "--output-dir", str(out),
         "--puya-path", str(PUYA), "--evm-calldata-routes", "--self-calls"],
        capture_output=True, text=True, env={k: v for k, v in os.environ.items() if k != "PYTHONPATH"})
    assert compiled.returncode == 0, compiled.stdout + compiled.stderr
    target_chain = Chain(out)
    target, _ = deploy_frozen(target_chain, "SelfCaller")
    chain = Chain(tmp_path / "caller")
    caller, creator = make_caller(chain)
    world = (chain, target, caller, creator, chain.new_account(2))
    run(world, calldata("g(uint256)", 42))
    assert chain.get(caller, "count()uint256") == 42
    assert chain.get(caller, "lastSender()address") == encoding.encode_address(bytes(32))
    assert authorities_returned(world)


def _split(data: bytes):
    return data[:4], data[4:]
