"""Transient boxes are deleted at every successful exit. Expectations: solc 0.8.34 on the EVM.

Each method writes t in its call; the next call reads t == 0 and the app holds no transient box ("t" ++ slot32
or the "t" index). Exits: normal return, Yul return(), Yul stop(), Yul return() reached by an internal call,
fallback(), raw tstore/tload at slots 0, 2^64 and 2^256-1, selfdestruct, and a proxy's exit after a routed
DELEGATECALL (--delegate-routes) whose copy wrote the words. A stale index (planted by a patched copy of the
program) makes the next transient read and the next new-word write fail: a missed cleanup never surfaces old words.
"""

from framework import as_int
from framework.compile import CompiledArtifacts
from framework.evm import app_evm_address, evm_call
from framework.storage_keys import transient_box_names
from framework.revert import Check

FIXTURE = "puyasolRegression/contracts/transient_exits.sol"
ROUTED_PROXY = "puyasolRegression/contracts/transient_routed_proxy.sol"


def _assert_clean(harness, app):
    assert transient_box_names(harness, app) == []
    assert as_int(harness.call(app, "read()").abi_return) == 0


def test_every_exit_clears(harness):
    app = harness.deploy(harness.compile(FIXTURE), "TransientExits", extra_funding_microalgos=1_000_000)
    assert as_int(harness.call(app, "plain()").abi_return) == 1
    _assert_clean(harness, app)
    assert as_int(harness.call(app, "yulReturn()").abi_return) == 2
    _assert_clean(harness, app)
    harness.call(app, "yulStop()")
    _assert_clean(harness, app)
    assert as_int(harness.call(app, "viaInternalReturn()").abi_return) == 4
    _assert_clean(harness, app)
    harness.call_raw(app, bytes.fromhex("deadbeef"))
    _assert_clean(harness, app)
    for slot in (0, 2**64, 2**256 - 1):
        assert as_int(harness.call(app, "rawSlot(uint256)", slot).abi_return) == 6
        assert transient_box_names(harness, app) == []
        assert as_int(harness.call(app, "readRaw(uint256)", slot).abi_return) == 0


def test_selfdestruct_exit_clears(harness):
    app = harness.deploy(harness.compile(FIXTURE), "TransientKill", extra_funding_microalgos=1_000_000)
    harness.call(app, "kill()", extra_fee=2_000)
    assert transient_box_names(harness, app) == []


def test_routed_delegatecall_exit_clears(harness):
    """The proxy writes no transient words itself; the implementation's routed copy writes the guard's word in the
    proxy's storage and leaves it to the proxy's call. The proxy's exit deletes it, so the next transaction's guard
    reads 0 (solc on the EVM: 1, 2, 3; the implementation's own count stays 0)."""
    artifacts = harness.compile(ROUTED_PROXY, extra_args=["--contract-abi", "evm", "--delegatable", "--delegate-calls", "--delegate-routes"])
    impl = harness.deploy(artifacts, "GuardedCounter", fund_wei=20_000_000)
    proxy = harness.deploy(artifacts, "RoutedProxy", fund_wei=20_000_000,
                           postinit_args=[app_evm_address(impl.app_id)])
    for expected in (1, 2, 3):
        assert evm_call(harness, proxy, "bump()", extra_fee=60_000, budget_pool=8) == (expected,)
        assert transient_box_names(harness, proxy) == []
    assert evm_call(harness, proxy, "count()") == (3,)
    assert evm_call(harness, impl, "count()") == (0,)
    assert transient_box_names(harness, impl) == []


_PLANT = """txn NumAppArgs
pushint 1
==
bz puyasol_plant_skip
txna ApplicationArgs 0
pushbytes "plant"
==
bz puyasol_plant_skip
pushbytes 0x74
pushbytes 0x{index}
box_put
pushbytes 0x{word_key}
pushbytes 0x{word}
box_put
pushint 1
return
puyasol_plant_skip:"""


def test_stale_index_fails_closed(harness, tmp_path):
    artifacts = harness.compile(FIXTURE)
    entry = dict(artifacts.by_contract["TransientExits"])
    lines = entry["approval_teal"].read_text().split("\n")
    at = next(i for i, line in enumerate(lines) if not line.startswith("#pragma"))
    word_key = (b"t" + bytes(32)).hex()
    plant = _PLANT.format(index="ff" * 32 + word_key, word_key=word_key, word=(5).to_bytes(32, "big").hex())
    patched = tmp_path / entry["approval_teal"].name
    patched.write_text("\n".join(lines[:at] + plant.split("\n") + lines[at:]))
    entry["approval_teal"] = patched
    app = harness.deploy(CompiledArtifacts(by_contract={"TransientExits": entry}), "TransientExits",
                         extra_funding_microalgos=1_000_000)
    harness.call_raw(app, b"plant")
    harness.call(app, "read()", expect_revert=Check("stale transient index"))
    harness.call(app, "rawSlot(uint256)", 5, expect_revert=Check("stale transient index"))
