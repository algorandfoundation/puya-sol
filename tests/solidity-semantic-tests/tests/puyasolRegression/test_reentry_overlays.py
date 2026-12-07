"""--reentrant-calls: re-entrant frames with copy-on-write storage overlays. The Uniswap V4 hook write-back shape
(the pool re-entered at depth 1 by the router's callback and at depth 2 by the hook inside swap). Expected values
are solc's."""

from functools import partial

from eth_abi import decode, encode
from framework.evm import app_evm_address, evm_call, setup_frames
from framework.values import evm_selector
from framework.revert import ErrorString

EVM = ["--contract-abi", "evm", "--delegatable", "--delegate-calls", "--reentrant-calls"]


call = partial(evm_call, extra_fee=400_000, budget_pool=12)


def test_hook_write_back_at_depth_2(harness):
    artifacts = harness.compile("puyasolRegression/contracts/reentry_overlays.sol", extra_args=EVM)
    pool = harness.deploy(artifacts, "MockPoolManager", fund_wei=20_000_000)
    hook = harness.deploy(artifacts, "MockHook", fund_wei=20_000_000)
    router = harness.deploy(artifacts, "MockRouter", fund_wei=20_000_000)
    setup_frames(harness, pool, hook, router)
    call(harness, hook, "setPool(address)", [app_evm_address(pool.app_id)], ())
    call(harness, router, "set(address,address)", [app_evm_address(pool.app_id), app_evm_address(hook.app_id)], ())
    # go(10): router callback (router frame 1) -> swap (pool frame 1) -> hook -> take/sync/settle (pool frame 2)
    assert call(harness, router, "go(uint256)", [10]) == (10,)
    assert call(harness, pool, "price()") == (10,)
    assert call(harness, pool, "swaps()") == (1,)
    assert call(harness, pool, "synced()") == (1,)
    assert call(harness, pool, "paid(address)", [app_evm_address(hook.app_id)]) == (5,)
    assert call(harness, hook, "calls()") == (1,)
    assert call(harness, hook, "seenPrice()") == (0,)          # read before swap's write
    assert call(harness, router, "swapDelta()", (), ("int256",)) == (10,)
    assert call(harness, pool, "isUnlocked()", (), ("bool",)) == (False,)
    assert call(harness, pool, "delta(address)", [app_evm_address(router.app_id)], ("int256",)) == (0,)
    # again: the frames serve a new session (stale copies dropped), values accumulate
    assert call(harness, router, "go(uint256)", [4]) == (14,)
    assert call(harness, pool, "price()") == (14,)
    assert call(harness, pool, "paid(address)", [app_evm_address(hook.app_id)]) == (7,)
    assert call(harness, pool, "synced()") == (2,)
    assert call(harness, hook, "seenPrice()") == (10,)
    # outside unlock the pool stays locked
    call(harness, pool, "sync()", reverts=ErrorString('locked'))


def test_deep_chains_reach_the_avm_call_depth_limit(harness):
    """The AVM nests app calls 8 levels below the top-level call; chains of 8 nested calls run and every level's
    write merges back, a 9th level is rejected (the whole call reverts). Low-level self-calls re-enter one app at
    every level (its frame apps, depths 1..8); high-level self-calls run through fresh delegate copies; a
    ping-pong re-enters two apps every other level."""
    artifacts = harness.compile("puyasolRegression/contracts/deep_reentry.sol", extra_args=EVM)
    deep = harness.deploy(artifacts, "Deep", fund_wei=20_000_000)
    ping = harness.deploy(artifacts, "Ping", fund_wei=20_000_000)
    pong = harness.deploy(artifacts, "Pong", fund_wei=20_000_000)
    setup_frames(harness, deep, ping, pong)
    call(harness, ping, "set(address)", [app_evm_address(pong.app_id)], ())
    call(harness, pong, "set(address)", [app_evm_address(ping.app_id)], ())
    reached = {}
    for name, app, signature, args in (("self", deep, "selfChain(uint256,uint256)", lambda n: [n, 0]),
                                       ("low-level self", deep, "lowChain(uint256,uint256)", lambda n: [n, 0]),
                                       ("pingpong", ping, "ping(uint256)", lambda n: [n])):
        for n in range(1, 10):
            result = harness.call_raw(app, evm_selector(signature), extra_args=(encode(
                ["uint256"] * len(args(n)), args(n)),), extra_fee=800_000, budget_pool=14, allow_revert=True)
            if result.reverted:
                reached[name] = (n, result)
                break
    # n nested calls below the root call: the AVM allows 8 levels of nested app calls
    print("first rejected chain length:", {k: v[0] for k, v in reached.items()},
          {k: str(v[1].fail_message)[:240] for k, v in reached.items()})
    assert {k: v[0] for k, v in reached.items()} == {"self": 9, "low-level self": 9, "pingpong": 9}, reached
    # what stops the ninth level: the AVM's call depth, or for the low-level chain its refusal of a self-call
    assert {k: v[1].failure for k, v in reached.items()} == {
        "self": "call-depth", "low-level self": "self-call", "pingpong": "call-depth"}, reached
    # every level of the deepest chains committed its write
    assert call(harness, ping, "count()")[0] + call(harness, pong, "count()")[0] == sum(range(2, 10))


def test_reentry_while_a_delegate_copy_runs(harness):
    """PositionManager.multicall's shape: the router delegatecalls itself (go), the copy unlocks the pool, the pool
    calls back the router: a re-entry of the router while its delegate copy runs (its next frame serves it)."""
    artifacts = harness.compile("puyasolRegression/contracts/reentry_overlays.sol", extra_args=EVM)
    pool = harness.deploy(artifacts, "MockPoolManager", fund_wei=20_000_000)
    hook = harness.deploy(artifacts, "MockHook", fund_wei=20_000_000)
    router = harness.deploy(artifacts, "MockRouter", fund_wei=20_000_000)
    setup_frames(harness, pool, hook, router)
    call(harness, hook, "setPool(address)", [app_evm_address(pool.app_id)], ())
    call(harness, router, "set(address,address)", [app_evm_address(pool.app_id), app_evm_address(hook.app_id)], ())
    go = evm_selector("go(uint256)") + encode(["uint256"], [6])
    (results,) = call(harness, router, "multicall(bytes[])", [[go]], ("bytes[]",))
    assert decode(["uint256"], results[0]) == (6,)
    assert call(harness, router, "swapDelta()", (), ("int256",)) == (6,)       # the callback's write, merged
    assert call(harness, pool, "price()") == (6,)


def test_native_value_through_frames(harness):
    """Native ETH in re-entry frames: a frame pays from its app's escrow (lent to it for the call-out): the
    router's frame pays settle{value}, the pool's frame pays a native take back to the router; both escrows
    come back to their apps."""
    from algosdk import logic
    artifacts = harness.compile("puyasolRegression/contracts/reentry_native.sol", extra_args=EVM)
    pool = harness.deploy(artifacts, "NPool", fund_wei=20_000_000)
    router = harness.deploy(artifacts, "NRouter", fund_wei=20_000_000)
    setup_frames(harness, pool, router)
    call(harness, router, "set(address)", [app_evm_address(pool.app_id)], ())
    algod = harness.localnet.algod
    pool_before = call(harness, pool, "bal()")[0]
    pool_min_before = algod.account_info(logic.get_application_address(pool.app_id))["min-balance"]
    info = algod.account_info(logic.get_application_address(router.app_id))
    router_before = info["amount"] - info["min-balance"]
    r = harness.call_raw(router, evm_selector("go(uint256,uint256)"),
                         extra_args=(encode(["uint256", "uint256"], [50_000, 30_000]),),
                         extra_fee=400_000, budget_pool=12, payment_wei=50_000, allow_revert=True)
    assert not r.reverted, r.fail_message
    # the router got 50k with the call, paid 50k in and took 30k out: it holds 30k; the pool 20k more
    assert decode(["uint256"], r.logs[-1][4:])[0] - router_before == 30_000
    # address(this).balance is what the app can spend: +20k, less the minimum balance of the storage it created
    pool_min_after = algod.account_info(logic.get_application_address(pool.app_id))["min-balance"]
    assert call(harness, pool, "bal()")[0] - pool_before + (pool_min_after - pool_min_before) == 20_000
    assert call(harness, pool, "delta(address)", [app_evm_address(router.app_id)], ("int256",)) == (20_000,)
    for app in (pool, router):                  # the escrows are their apps' again
        assert algod.account_info(logic.get_application_address(app.app_id)).get("auth-addr") is None


def test_deepest_frame_write_read_after_the_call_returns(harness):
    """Uniswap V3 SwapRouter.exactOutput: the last hop's callback (the router re-entered `hops` deep) writes the
    router's storage; the outermost frame (the router, or its multicall delegate copy) reads it after its swap call
    returns: every frame's write must be merged up through the frames above it."""
    artifacts = harness.compile("puyasolRegression/contracts/reentry_nested_write.sol", extra_args=EVM)
    pools = [harness.deploy(artifacts, "HopPool", fund_wei=20_000_000) for _ in range(3)]
    router = harness.deploy(artifacts, "HopRouter", fund_wei=20_000_000)
    setup_frames(harness, router, *pools)
    call(harness, router, "set(address,address,address)", [app_evm_address(p.app_id) for p in pools], ())
    n = 0
    for hops in (1, 2, 3):
        n += 1
        assert call(harness, router, "exactOutput(uint256)", [hops]) == (40 + n,), hops
    for hops in (1, 2, 3):
        n += 1
        out = evm_selector("exactOutput(uint256)") + encode(["uint256"], [hops])
        (results,) = call(harness, router, "multicall(bytes[])", [[out]], ("bytes[]",))
        assert decode(["uint256"], results[0]) == (40 + n,), ("multicall", hops)
    assert call(harness, router, "seen()") == (6,)


def test_constructor_calls_out_before_its_frames_exist(harness):
    """A constructor runs before the app's frames can be set up (the 0xfffffffe route): it calls out without a frame,
    as does a call made before the setup. solc: id is 1 after construction, then 2."""
    artifacts = harness.compile("puyasolRegression/contracts/reentry_constructor_call.sol", extra_args=EVM)
    registry = harness.deploy(artifacts, "CtorRegistry", fund_wei=20_000_000)
    registered = harness.deploy(artifacts, "CtorRegistered", fund_wei=20_000_000,
                                ctor_args=[app_evm_address(registry.app_id)], postinit_inner_txns=4)
    assert call(harness, registered, "id()") == (1,)
    assert call(harness, registered, "again(address)", [app_evm_address(registry.app_id)]) == (2,)
    assert call(harness, registry, "count()") == (2,)


def test_frame_sweep_leaves_the_deposit_of_its_pending_storage(harness):
    """A re-entered frame creates storage, then sends its whole balance (Uniswap V4 PositionManager: MINT_POSITION,
    SETTLE_PAIR, SWEEP(native) in unlockCallback). The frame's writes reach the app's boxes when it is merged, after
    the send: address(this).balance in the frame must already leave their deposit, as when the app runs the code
    itself, or the merge leaves the escrow below its minimum balance. EVM (solc): the call succeeds, the sink gets
    the vault's whole balance, the vault keeps 0 and position 1 (1001)."""
    from algosdk import logic
    artifacts = harness.compile("puyasolRegression/contracts/reentry_sweep.sol", extra_args=EVM)
    vault = harness.deploy(artifacts, "SweepVault", fund_wei=20_000_000)
    caller = harness.deploy(artifacts, "SweepCaller", fund_wei=20_000_000)
    sink = harness.deploy(artifacts, "SweepSink", fund_wei=20_000_000)
    setup_frames(harness, vault, caller)
    algod = harness.localnet.algod
    escrow = logic.get_application_address(vault.app_id)
    vault_before = call(harness, vault, "bal()")[0]
    min_before = algod.account_info(escrow)["min-balance"]
    sink_before = call(harness, sink, "bal()")[0]
    r = harness.call_raw(vault, evm_selector("enter(address,address)"),
                         extra_args=(encode(["address", "address"],
                                            [app_evm_address(caller.app_id), app_evm_address(sink.app_id)]),),
                         extra_fee=400_000, budget_pool=12, payment_wei=50_000, allow_revert=True)
    assert not r.reverted, r.fail_message
    deposit = algod.account_info(escrow)["min-balance"] - min_before
    assert deposit > 0                                              # the position is new storage
    assert call(harness, vault, "positions(uint256)", [1]) == (1001,)
    assert call(harness, vault, "bal()") == (0,)                    # swept, as on the EVM
    # the sink got what the vault could spend: its balance before and the 50k sent, less the new storage's deposit
    assert call(harness, sink, "bal()")[0] - sink_before == vault_before + 50_000 - deposit


def test_frame_reads_a_box_that_shares_a_filter_bit_with_one_it_wrote(harness):
    """The overlay index's bit filter: slots 0 and 32768 share a bit. The frame writes slot 32768, then reads slot 0,
    which it does not hold: the read must reach the app's own value (7), and the write must be merged (5)."""
    artifacts = harness.compile("puyasolRegression/contracts/reentry_filter.sol", extra_args=EVM)
    vault = harness.deploy(artifacts, "FVault", fund_wei=20_000_000)
    caller = harness.deploy(artifacts, "FCaller", fund_wei=20_000_000)
    setup_frames(harness, vault, caller)
    call(harness, vault, "set(uint256)", [7], ())
    assert call(harness, caller, "go(address,uint256)", [app_evm_address(vault.app_id), 5]) == (12,)
    assert call(harness, vault, "first()") == (7,)
    assert call(harness, vault, "far()") == (5,)
    assert call(harness, caller, "go(address,uint256)", [app_evm_address(vault.app_id), 9]) == (16,)
    assert call(harness, vault, "far()") == (9,)


def test_frame_copies_beyond_its_funding_are_paid_from_the_app(harness):
    """A frame holds a copy of every box it writes, paid from its own account, which gets 1 Algo when it is set up.
    24 new mapping values need 1,140,500 microAlgos there (130,100, then 42,100 a box: the copy and its index entry):
    the frame takes the rest from the app's escrow, then calls out. At its next session it drops the copies and gives
    back what it holds above its 1 Algo. solc: 300 (1 + ... + 24), then 2,700 (101 + ... + 124), then 201."""
    import base64
    from algosdk import logic
    artifacts = harness.compile("puyasolRegression/contracts/reentry_frame_deposits.sol", extra_args=EVM)
    vault = harness.deploy(artifacts, "DVault", fund_wei=20_000_000)
    caller = harness.deploy(artifacts, "DCaller", fund_wei=20_000_000)
    ping = harness.deploy(artifacts, "DPing", fund_wei=20_000_000)
    setup_frames(harness, vault, caller)
    go = partial(evm_call, extra_fee=600_000, budget_pool=15)
    addresses = [app_evm_address(vault.app_id), app_evm_address(ping.app_id)]
    assert go(harness, caller, "go(address,address,uint256,uint256)", [*addresses, 0, 24]) == (300,)
    assert call(harness, vault, "m(uint256)", [23]) == (24,)
    assert go(harness, caller, "go(address,address,uint256,uint256)", [*addresses, 100, 24]) == (2700,)
    assert call(harness, vault, "m(uint256)", [0]) == (1,)
    assert call(harness, vault, "m(uint256)", [123]) == (124,)
    assert go(harness, caller, "go(address,address,uint256,uint256)", [*addresses, 200, 1]) == (201,)
    assert call(harness, ping, "pings()") == (3,)
    algod = harness.localnet.algod
    state = {base64.b64decode(item["key"]): item["value"].get("uint", 0)
             for item in algod.application_info(vault.app_id)["params"]["global-state"]}
    frame = logic.get_application_address(state[b"__f1"])
    assert algod.account_info(frame)["amount"] == 1_000_000
