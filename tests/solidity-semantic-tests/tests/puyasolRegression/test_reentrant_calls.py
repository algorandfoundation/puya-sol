"""--reentrant-calls: A -> B -> A calls (the Uniswap V4 unlock callback) run in the re-entered app's frame apps.
Expected values are solc's."""

from functools import partial

from framework.evm import app_evm_address, evm_call, setup_frames
from framework.revert import ErrorString

EVM = ["--contract-abi", "evm", "--delegatable", "--delegate-calls", "--reentrant-calls"]


call = partial(evm_call, extra_fee=200_000, budget_pool=8)


def test_unlock_callback(harness):
    artifacts = harness.compile("puyasolRegression/contracts/evm/reentrant_calls.sol", extra_args=EVM)
    pool = harness.deploy(artifacts, "Pool", fund_wei=20_000_000)
    router = harness.deploy(artifacts, "Router", fund_wei=20_000_000)
    setup_frames(harness, pool, router)
    call(harness, router, "setPool(address)", [app_evm_address(pool.app_id)], ())
    # go -> Pool.unlock -> Router.callback (Router re-entered) -> Pool.add x2 (Pool re-entered)
    assert call(harness, router, "go(uint256)", [5]) == (10,)
    assert call(harness, pool, "total()") == (10,)
    assert call(harness, pool, "calls()") == (2,)
    assert call(harness, router, "seen()") == (5,)
    (last,) = call(harness, pool, "lastCaller()", (), ("address",))
    assert last.lower() == app_evm_address(router.app_id)
    assert call(harness, pool, "unlocked()", (), ("bool",)) == (False,)
    # Twice: the frames serve a new session, the values accumulate.
    assert call(harness, router, "go(uint256)", [3]) == (16,)
    assert call(harness, pool, "calls()") == (4,)
    # Outside unlock the pool stays locked.
    call(harness, pool, "add(uint256)", [1], reverts=ErrorString('locked'))


def test_transient_flash_accounting(harness):
    """Box-backed transient storage: the lock and the per-caller deltas (hashed transient slots) are shared by the outer
    unlock frame and the re-entrant frames, and gone (zero) after the transaction."""
    artifacts = harness.compile("puyasolRegression/contracts/transient_reentrant.sol",
                                extra_args=EVM)
    pool = harness.deploy(artifacts, "TPool", fund_wei=20_000_000)
    router = harness.deploy(artifacts, "TRouter", fund_wei=20_000_000)
    setup_frames(harness, pool, router)
    call(harness, router, "setPool(address,bool)", [app_evm_address(pool.app_id), False], ())
    assert call(harness, router, "go(uint256)", [5]) == (5,)
    # Mid-callback the router read its own delta through the re-entered pool (set by swap).
    assert call(harness, router, "midDelta()", (), ("int256",)) == (5,)
    assert call(harness, pool, "total()") == (5,)
    # After the transaction: unlocked flag and delta read zero (their boxes deleted).
    assert call(harness, pool, "isUnlocked()", (), ("bool",)) == (False,)
    assert call(harness, pool, "deltaOf(address)", [app_evm_address(router.app_id)], ("int256",)) == (0,)
    assert call(harness, router, "go(uint256)", [3]) == (3,)
    assert call(harness, pool, "total()") == (8,)
    # A callback that does not settle: unlock reverts on the unsettled delta, nothing changes.
    call(harness, router, "setPool(address,bool)", [app_evm_address(pool.app_id), True], ())
    call(harness, router, "go(uint256)", [4], reverts=ErrorString('unsettled'))
    assert call(harness, pool, "total()") == (8,)
    # Outside unlock the pool is locked.
    call(harness, pool, "swap(int256)", [1], reverts=ErrorString('locked'))
