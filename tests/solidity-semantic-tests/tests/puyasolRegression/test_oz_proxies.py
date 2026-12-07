"""OpenZeppelin v5 proxies as real proxies under `--delegatable` (EVM profile; the
last test covers what the ARC-4 profile supports).

The proxy application holds the storage; its fallback DELEGATECALLs a delegate
copy of the implementation's published program. Fixture: contracts/oz_proxies_unit.sol
(flattened OZ v5 closure + test implementations). Expected values are solc/EVM
semantics read from the OZ sources (and checked once against py-evm offline).
AVM divergences these tests live with (docs/src/content/docs/evm/): a revert inside a
delegate copy or an inner call aborts the whole transaction, so only a
top-level revert carries a payload; msg.value is microAlgos.
"""
from contextlib import contextmanager
from functools import partial
from types import SimpleNamespace

import msgpack
from algosdk.abi import Method
from algosdk.encoding import encode_address
from algosdk.logic import get_application_address
from Crypto.Hash import keccak
from eth_abi import decode, encode

from framework.evm import app_evm_address, evm_call, evm_call_result
from framework.xchain import funded_user
from framework.values import evm_selector
from framework.revert import Check, ErrorString, RawRevert

SOURCE = "puyasolRegression/contracts/oz_proxies_unit.sol"
EVM = ["--contract-abi", "evm", "--delegatable", "--delegate-calls", "--events", "evm",
       "--allow-divergence", "gasleft", "--allow-divergence", "low-level-call-outcome",
       "--allow-divergence", "try-catch"]
FEES = dict(extra_fee=100_000, budget_pool=8)
call = partial(evm_call, **FEES)
call_result = partial(evm_call_result, **FEES)
RETURN = bytes.fromhex("151f7c75")
ENVELOPE_SIZES = (68, 100)
IMPLEMENTATION_SLOT = bytes.fromhex("360894a13ba1a3210667c828492db98dca3e2076cc3735a920a3ca505d382bbc")
ZERO = "0x" + "00" * 20


def k(text):
    return keccak.new(digest_bits=256, data=text.encode()).digest()


def event(signature, indexed=(), data_types=(), data=()):
    """An EVM log as --events evm writes it: topic0 ++ indexed topics ++ ABI data."""
    return (k(signature) + b"".join(encode([kind], [value]) for kind, value in indexed)
            + encode(list(data_types), list(data)))


def upgraded(app):
    return event("Upgraded(address)", [("address", addr(app))])


def initialized(version):
    return event("Initialized(uint64)", (), ["uint64"], [version])


def calldata(signature, *values):
    types = signature.split("(", 1)[1][:-1]
    return evm_selector(signature) + encode(types.split(",") if types else [], list(values))


def addr(app):
    return app_evm_address(app.app_id if hasattr(app, "app_id") else app)


def app_account(app):
    """An application's ARC-4-profile address: 24 zero bytes ++ its id."""
    return encode_address(bytes(24) + (app.app_id if hasattr(app, "app_id") else app).to_bytes(8, "big"))


def account_address(account):
    """An Ethereum user's EVM-profile address: its identity E (it calls through its xchain account A(E))."""
    return "0x" + account.identity.hex()


def same(a, b):
    return a.lower() == b.lower()


def next_round(harness):
    return harness.localnet.algod.status()["last-round"] + 1


def logs_since(harness, first_round):
    """{app id: [event logs]} of every application call confirmed since `first_round`,
    inner calls included; a delegate copy's logs belong to its storage application
    (EVM logs them at the delegating address); return records are dropped."""
    algod = harness.localnet.algod
    found = {}

    def walk(entry):
        txn = entry.get(b"txn", {})
        if txn.get(b"type") != b"appl":
            return
        app = txn.get(b"apid") or entry.get(b"apid")
        note = txn.get(b"note", b"")
        if note[:4] == b"pdlg" and len(note) in ENVELOPE_SIZES:
            app = int.from_bytes(note[4:12], "big")
        applied = entry.get(b"dt", {})
        found.setdefault(app, []).extend(log for log in applied.get(b"lg", []) if log[:4] != RETURN)
        for inner in applied.get(b"itx", []):
            walk(inner)

    for rnd in range(first_round, algod.status()["last-round"] + 1):
        block = msgpack.unpackb(algod.block_info(round_num=rnd, response_format="msgpack"),
                                raw=True, strict_map_key=False)
        for entry in block[b"block"].get(b"txns", []):
            walk(entry)
    return found


def stranger(harness):
    """Another Ethereum key, funded at its xchain account."""
    return funded_user(harness.localnet, 20_000_000)


@contextmanager
def acting_as(harness, account):
    """Calls inside are sent (and paid) by `account`."""
    saved = harness.localnet.account
    harness.localnet.account = account
    try:
        yield
    finally:
        harness.localnet.account = saved


def reverts(harness, app, signature, arguments=(), *, reason, **options):
    """The call reverts (simulated) on `reason` (framework.revert): another failure fails the test."""
    return call_result(harness, app, signature, list(arguments), reverts=reason, **options)


def deploy(harness, artifacts, name, *constructor_args):
    if constructor_args:
        # A proxy constructor delegatecalls (and may create a ProxyAdmin): its __postInit needs
        # the opcode budget, references and inner-transaction fees of a full call.
        return harness.deploy(artifacts, name, postinit_args=list(constructor_args),
                              postinit_budget_pool=8, postinit_inner_txns=12)
    return harness.deploy(artifacts, name)


def app_handle(app_id):
    """A callable handle for an application the harness did not deploy (a `new` child, EVM profile: the harness
    calls it from its xchain account)."""
    return SimpleNamespace(app_id=app_id, app_addr=get_application_address(app_id), evm=True)


def admin_of(proxy_logs):
    """The ProxyAdmin a transparent proxy created: its AdminChanged(0, admin)."""
    changes = [decode(["address", "address"], log[32:]) for log in proxy_logs
               if log[:32] == k("AdminChanged(address,address)")]
    assert len(changes) == 1, changes
    previous, admin = changes[0]
    assert same(previous, ZERO)
    return app_handle(int(admin, 16))


def test_erc1967_proxy_runs_the_implementation_on_its_own_storage(harness):
    artifacts = harness.compile(SOURCE, extra_args=EVM)
    me = "0x" + harness.evm_sender.hex()
    first = next_round(harness)
    impl = deploy(harness, artifacts, "CounterV1")
    proxy = deploy(harness, artifacts, "ERC1967Proxy", addr(impl), calldata("initialize(uint256)", 41))
    logs = logs_since(harness, first)
    assert logs[impl.app_id] == [initialized(2**64 - 1)]
    assert sorted(logs[proxy.app_id]) == sorted([upgraded(impl), initialized(1)])

    # The constructor's initializer ran against the proxy's storage, msg.sender the deployer.
    assert call(harness, proxy, "value()") == (41,)
    assert same(call(harness, proxy, "owner()", returns=("address",))[0], me)
    assert call(harness, proxy, "version()") == (1,)

    # msg.sender / msg.value seen by the implementation are the caller's; its event is the proxy's.
    first = next_round(harness)
    result = call_result(harness, proxy, "setValue(uint256)", [99], payment_wei=12_345)
    assert event("ValueSet(address,uint256,uint256)", [("address", me)], ["uint256", "uint256"],
                 [99, 12_345]) in result.logs
    assert logs_since(harness, first).get(proxy.app_id) == [
        event("ValueSet(address,uint256,uint256)", [("address", me)], ["uint256", "uint256"], [99, 12_345])]
    assert call(harness, proxy, "value()") == (99,)
    assert same(call(harness, proxy, "lastSender()", returns=("address",))[0], me)
    assert call(harness, proxy, "lastValue()") == (12_345,)

    # Dynamic return data comes back through the proxy; address(this) is the proxy.
    tag, value, this = call(harness, proxy, "describe(string)", ["proxied"], returns=("string", "uint256", "address"))
    assert (tag, value) == ("proxied!", 99) and same(this, addr(proxy))
    assert call(harness, proxy, "guarded(uint256)", [3]) == (6,)

    # Reverts propagate: require string, custom error, unknown selector, and re-initialization.
    reverts(harness, proxy, "guarded(uint256)", [7], reason=ErrorString('seven is rejected'))
    other = stranger(harness)
    with acting_as(harness, other):
        reverts(harness, proxy, "guarded(uint256)", [3], reason=Check('NotOwner'))
    harness.call_raw(proxy, evm_selector("missing()"), extra_args=(b"",), expect_revert=RawRevert(b""))
    reverts(harness, proxy, "initialize(uint256)", [5], reason=Check('InvalidInitialization'))
    assert call(harness, proxy, "value()") == (99,)

    # The implementation's own storage is untouched, and its initializers are disabled.
    assert call(harness, impl, "value()") == (0,)
    assert same(call(harness, impl, "owner()", returns=("address",))[0], ZERO)
    assert call(harness, impl, "lastValue()") == (0,)
    result = reverts(harness, impl, "initialize(uint256)", [1], reason=Check('InvalidInitialization'))
    assert result.revert_data == evm_selector("InvalidInitialization()"), result.revert_data.hex()


def test_transparent_proxy_upgrade_through_proxy_admin(harness):
    artifacts = harness.compile(SOURCE, extra_args=EVM)
    me = "0x" + harness.evm_sender.hex()
    v1 = deploy(harness, artifacts, "CounterV1")
    v2 = deploy(harness, artifacts, "CounterV2")
    first = next_round(harness)
    proxy = deploy(harness, artifacts, "TransparentUpgradeableProxy", addr(v1), me,
                   calldata("initialize(uint256)", 41))
    logs = logs_since(harness, first)
    admin = admin_of(logs[proxy.app_id])
    assert sorted(logs[proxy.app_id]) == sorted([
        upgraded(v1), initialized(1),
        event("AdminChanged(address,address)", (), ["address", "address"], [ZERO, addr(admin)])])
    # The constructor's `new ProxyAdmin(initialOwner)`.
    assert logs[admin.app_id] == [event("OwnershipTransferred(address,address)", [("address", ZERO), ("address", me)])]
    assert same(call(harness, admin, "owner()", returns=("address",))[0], me)
    assert call(harness, admin, "UPGRADE_INTERFACE_VERSION()", returns=("string",)) == ("5.0.0",)

    # Anyone but the admin reaches the implementation.
    assert call(harness, proxy, "value()") == (41,)
    call(harness, proxy, "setValue(uint256)", [50], returns=())
    assert call(harness, proxy, "version()") == (1,)
    # upgradeToAndCall is the implementation's (it has none) for a non-admin caller.
    reverts(harness, proxy, "upgradeToAndCall(address,bytes)", [addr(v2), b""], reason=RawRevert(b""))

    # Only the ProxyAdmin's owner upgrades.
    other = stranger(harness)
    with acting_as(harness, other):
        result = reverts(harness, admin, "upgradeAndCall(address,address,bytes)", [addr(proxy), addr(v2), b""], reason=Check('OwnableUnauthorizedAccount'))
    # A top-level revert carries solc's payload.
    assert result.revert_data == calldata("OwnableUnauthorizedAccount(address)", account_address(other)), \
        result.revert_data.hex()
    assert call(harness, proxy, "version()") == (1,)

    # upgradeAndCall: state kept, new logic and new storage, the call data ran in the proxy.
    first = next_round(harness)
    call(harness, admin, "upgradeAndCall(address,address,bytes)",
         [addr(proxy), addr(v2), calldata("migrate(uint256)", 5)], returns=())
    assert sorted(logs_since(harness, first)[proxy.app_id]) == sorted([
        upgraded(v2), initialized(2), event("Migrated(uint256)", (), ["uint256"], [5])])
    assert call(harness, proxy, "version()") == (2,)
    assert call(harness, proxy, "value()") == (50,)
    assert same(call(harness, proxy, "owner()", returns=("address",))[0], me)
    assert call(harness, proxy, "extra()") == (5,)
    assert call(harness, proxy, "increment()") == (51,)
    assert call(harness, proxy, "extra()") == (15,)
    # reinitializer(2) already ran.
    reverts(harness, admin, "upgradeAndCall(address,address,bytes)",
            [addr(proxy), addr(v2), calldata("migrate(uint256)", 6)], reason=Check('InvalidInitialization'))
    assert call(harness, proxy, "extra()") == (15,)
    # Neither implementation's storage moved.
    assert call(harness, v1, "value()") == (0,)
    assert call(harness, v2, "extra()") == (0,)


def test_transparent_proxy_denies_its_admin(harness):
    """The admin may only call upgradeToAndCall (ProxyDeniedAdminAccess otherwise).
    The admin of an OZ v5 proxy is its ProxyAdmin, which calls nothing else, so
    AdminSlotTransparentProxy makes the admin the ERC-1967 admin slot once set
    (OZ v4's rule) and an upgrade's call data rotates it to AdminProbe."""
    artifacts = harness.compile(SOURCE, extra_args=EVM)
    me = "0x" + harness.evm_sender.hex()
    v1 = deploy(harness, artifacts, "CounterV1")
    v2 = deploy(harness, artifacts, "CounterV2")
    probe = deploy(harness, artifacts, "AdminProbe")
    first = next_round(harness)
    proxy = deploy(harness, artifacts, "AdminSlotTransparentProxy", addr(v1), me, calldata("initialize(uint256)", 7))
    admin = admin_of(logs_since(harness, first)[proxy.app_id])

    first = next_round(harness)
    call(harness, admin, "upgradeAndCall(address,address,bytes)",
         [addr(proxy), addr(v1), calldata("rotateAdmin(address)", addr(probe))], returns=())
    assert sorted(logs_since(harness, first)[proxy.app_id]) == sorted([
        upgraded(v1), event("AdminChanged(address,address)", (), ["address", "address"], [addr(admin), addr(probe)])])

    # The admin calling anything else is rejected; everyone else still reaches the implementation.
    reverts(harness, probe, "readValue(address)", [addr(proxy)], reason=Check('ProxyDeniedAdminAccess'))
    assert call(harness, proxy, "value()") == (7,)
    # The admin's upgradeToAndCall is the proxy's own.
    call(harness, probe, "upgrade(address,address,bytes)", [addr(proxy), addr(v2), calldata("migrate(uint256)", 3)],
         returns=())
    assert call(harness, proxy, "version()") == (2,)
    assert call(harness, proxy, "extra()") == (3,)
    # The ProxyAdmin is no longer the admin: its upgradeToAndCall goes to the implementation (none there).
    reverts(harness, admin, "upgradeAndCall(address,address,bytes)", [addr(proxy), addr(v1), b""], reason=RawRevert(b""))
    assert call(harness, proxy, "version()") == (2,)


def test_uups_upgrade(harness):
    artifacts = harness.compile(SOURCE, extra_args=EVM)
    me = "0x" + harness.evm_sender.hex()
    u1 = deploy(harness, artifacts, "UupsV1")
    u2 = deploy(harness, artifacts, "UupsV2")
    not_uups = deploy(harness, artifacts, "NotUups")
    wrong_uuid = deploy(harness, artifacts, "WrongUuid")
    first = next_round(harness)
    proxy = deploy(harness, artifacts, "ERC1967Proxy", addr(u1), calldata("initialize(address,uint256)", me, 10))
    assert sorted(logs_since(harness, first)[proxy.app_id]) == sorted([
        upgraded(u1), initialized(1),
        event("OwnershipTransferred(address,address)", [("address", ZERO), ("address", me)])])
    assert call(harness, proxy, "value()") == (10,)
    assert same(call(harness, proxy, "owner()", returns=("address",))[0], me)
    assert call(harness, proxy, "UPGRADE_INTERFACE_VERSION()", returns=("string",)) == ("5.0.0",)

    # proxiableUUID answers only outside a delegatecall; upgradeToAndCall only through the active proxy.
    assert call(harness, u1, "proxiableUUID()", returns=("bytes32",)) == (IMPLEMENTATION_SLOT,)
    reverts(harness, proxy, "proxiableUUID()", reason=Check('UUPSUnauthorizedCallContext'))
    result = reverts(harness, u1, "upgradeToAndCall(address,bytes)", [addr(u2), b""], reason=Check('UUPSUnauthorizedCallContext'))
    assert result.revert_data == evm_selector("UUPSUnauthorizedCallContext()"), result.revert_data.hex()

    # Initialized once.
    reverts(harness, proxy, "initialize(address,uint256)", [me, 11], reason=Check('InvalidInitialization'))
    assert call(harness, proxy, "value()") == (10,)

    # Only the owner sets or upgrades.
    other = stranger(harness)
    with acting_as(harness, other):
        reverts(harness, proxy, "setValue(uint256)", [1], reason=Check('OwnableUnauthorizedAccount'))
        reverts(harness, proxy, "upgradeToAndCall(address,bytes)", [addr(u2), b""], reason=Check('OwnableUnauthorizedAccount'))
    call(harness, proxy, "setValue(uint256)", [12], returns=())

    # A non-UUPS implementation (no proxiableUUID) and a wrong UUID are refused.
    reverts(harness, proxy, "upgradeToAndCall(address,bytes)", [addr(not_uups), b""], reason=RawRevert(b""))
    reverts(harness, proxy, "upgradeToAndCall(address,bytes)", [addr(wrong_uuid), b""], reason=Check('UUPSUnsupportedProxiableUUID'))
    assert call(harness, proxy, "version()") == (1,)

    first = next_round(harness)
    call(harness, proxy, "upgradeToAndCall(address,bytes)", [addr(u2), calldata("initializeV2(uint256)", 4)],
         returns=())
    assert sorted(logs_since(harness, first)[proxy.app_id]) == sorted([upgraded(u2), initialized(2)])
    assert call(harness, proxy, "version()") == (2,)
    assert call(harness, proxy, "value()") == (12,)
    assert call(harness, proxy, "extra()") == (4,)
    assert same(call(harness, proxy, "owner()", returns=("address",))[0], me)
    reverts(harness, proxy, "initializeV2(uint256)", [5], reason=Check('InvalidInitialization'))
    # The implementations' storage is their own.
    assert call(harness, u1, "value()") == (0,)
    assert same(call(harness, u1, "owner()", returns=("address",))[0], ZERO)


def test_beacon_proxies_share_an_upgrade(harness):
    artifacts = harness.compile(SOURCE, extra_args=EVM)
    me = "0x" + harness.evm_sender.hex()
    v1 = deploy(harness, artifacts, "CounterV1")
    v2 = deploy(harness, artifacts, "CounterV2")
    first = next_round(harness)
    beacon = deploy(harness, artifacts, "UpgradeableBeacon", addr(v1), me)
    assert sorted(logs_since(harness, first)[beacon.app_id]) == sorted([
        event("OwnershipTransferred(address,address)", [("address", ZERO), ("address", me)]), upgraded(v1)])
    assert same(call(harness, beacon, "implementation()", returns=("address",))[0], addr(v1))

    first = next_round(harness)
    one = deploy(harness, artifacts, "BeaconProxy", addr(beacon), calldata("initialize(uint256)", 1))
    two = deploy(harness, artifacts, "BeaconProxy", addr(beacon), calldata("initialize(uint256)", 2))
    logs = logs_since(harness, first)
    for proxy in (one, two):
        assert sorted(logs[proxy.app_id]) == sorted([
            event("BeaconUpgraded(address)", [("address", addr(beacon))]), initialized(1)])
    assert [call(harness, p, "value()") for p in (one, two)] == [(1,), (2,)]
    call(harness, one, "setValue(uint256)", [10], returns=())
    assert [call(harness, p, "value()") for p in (one, two)] == [(10,), (2,)]
    assert [call(harness, p, "version()") for p in (one, two)] == [(1,), (1,)]

    other = stranger(harness)
    with acting_as(harness, other):
        result = reverts(harness, beacon, "upgradeTo(address)", [addr(v2)], reason=Check('OwnableUnauthorizedAccount'))
    assert result.revert_data == calldata("OwnableUnauthorizedAccount(address)", account_address(other)), \
        result.revert_data.hex()
    # An implementation without code is refused.
    result = reverts(harness, beacon, "upgradeTo(address)", [me], reason=Check('BeaconInvalidImplementation'))
    assert result.revert_data == calldata("BeaconInvalidImplementation(address)", me), result.revert_data.hex()

    first = next_round(harness)
    call(harness, beacon, "upgradeTo(address)", [addr(v2)], returns=())
    assert logs_since(harness, first)[beacon.app_id] == [upgraded(v2)]
    assert same(call(harness, beacon, "implementation()", returns=("address",))[0], addr(v2))
    # One beacon upgrade switches both proxies; their storage is kept.
    assert [call(harness, p, "version()") for p in (one, two)] == [(2,), (2,)]
    assert [call(harness, p, "value()") for p in (one, two)] == [(10,), (2,)]
    assert call(harness, two, "increment()") == (3,)
    assert [call(harness, p, "extra()") for p in (one, two)] == [(0,), (10,)]
    assert call(harness, v1, "value()") == (0,) and call(harness, v2, "value()") == (0,)


def arc4_call(harness, app, signature, *arguments, reverts=False):
    """A raw ARC-4 call (a proxy has no ARC-56 methods of its own): the decoded return, or the Result."""
    method = Method.from_signature(signature)
    result = harness.call_raw(app, method.get_selector(),
                              extra_args=tuple(arg.type.encode(value) for arg, value in zip(method.args, arguments)),
                              expect_revert=reverts, **FEES)
    if reverts or method.returns.type == "void":
        return result
    assert result.logs and result.logs[-1][:4] == RETURN, result.logs[-1:]
    return method.returns.type.decode(result.logs[-1][4:])


def test_arc4_profile_forwards_through_a_transparent_proxy(harness):
    """ARC-4 profile: the proxy forwards an ARC-4 call (its routed selector and
    argument) to the implementation's copy. Single-argument methods only: the
    fallback's msg.data is the ARC-4 concatenation, forwarded as the two-argument
    raw carrier (EVM_DIVERGENCE, calldata conventions); ProxyAdmin.upgradeAndCall
    does not work here, as the proxy abi.decodes ARC-4 msg.data as EVM calldata."""
    artifacts = harness.compile(SOURCE, extra_args=["--delegatable", "--delegate-calls"])
    me = harness.localnet.account.address
    v1 = deploy(harness, artifacts, "CounterV1")
    initialize = Method.from_signature("initialize(uint256)void").get_selector() + (41).to_bytes(32, "big")
    proxy = deploy(harness, artifacts, "TransparentUpgradeableProxy", app_account(v1), me, initialize)
    (admin,) = harness.localnet.algod.account_info(proxy.app_addr)["created-apps"]
    assert arc4_call(harness, app_handle(admin["id"]), "owner()address") == me

    assert arc4_call(harness, proxy, "value()uint256") == 41
    assert arc4_call(harness, proxy, "owner()address") == me
    arc4_call(harness, proxy, "setValue(uint256)void", 50)
    assert arc4_call(harness, proxy, "lastSender()address") == me
    assert arc4_call(harness, proxy, "describe(string)(string,uint256,address)", "x") == ["x!", 50, app_account(proxy)]
    assert arc4_call(harness, proxy, "guarded(uint256)uint256", 3) == 6
    arc4_call(harness, proxy, "guarded(uint256)uint256", 7, reverts=ErrorString('seven is rejected'))
    arc4_call(harness, proxy, "initialize(uint256)void", 5, reverts=Check('InvalidInitialization'))
    assert arc4_call(harness, proxy, "value()uint256") == 50
    assert arc4_call(harness, v1, "value()uint256") == 0
