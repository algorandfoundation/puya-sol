"""Tests for the state category."""
import pytest

from framework import as_int
from framework.compile import CompileError


def test_blobhash(harness):
    """EIP-4844 blob hashes have no AVM execution-context equivalent."""
    with pytest.raises(CompileError, match=r"unsupported EVM feature: blobhash\(\)"):
        harness.compile_and_deploy("state/contracts/blobhash.sol")

def test_block_basefee(harness):
    app = harness.compile_and_deploy("state/contracts/block_basefee.sol")
    # f() -> 0
    assert as_int(harness.call(app, "f()").abi_return) == 0
    # g() -> 0
    assert as_int(harness.call(app, "g()").abi_return) == 0
    # f() -> 0
    assert as_int(harness.call(app, "f()").abi_return) == 0
    # g() -> 0
    assert as_int(harness.call(app, "g()").abi_return) == 0

def test_block_blobbasefee(harness):
    app = harness.compile_and_deploy("state/contracts/block_blobbasefee.sol")
    # f() -> 0
    assert as_int(harness.call(app, "f()").abi_return) == 0
    # g() -> 0
    assert as_int(harness.call(app, "g()").abi_return) == 0
    # f() -> 0
    assert as_int(harness.call(app, "f()").abi_return) == 0
    # g() -> 0
    assert as_int(harness.call(app, "g()").abi_return) == 0

def test_block_chainid(harness):
    app = harness.compile_and_deploy("state/contracts/block_chainid.sol")
    # f() -> true
    r = harness.call(app, "f()")
    assert bool(as_int(r.abi_return)) is True
    # f() -> true
    r = harness.call(app, "f()")
    assert bool(as_int(r.abi_return)) is True
    # f() -> true
    r = harness.call(app, "f()")
    assert bool(as_int(r.abi_return)) is True

def test_block_coinbase(harness):
    app = harness.compile_and_deploy(
        "state/contracts/block_coinbase.sol",
        extra_args=["--evm-coinbase", "0x1111111111111111111111111111111111111111"],
    )
    # f() -> true
    r = harness.call(app, "f()")
    assert bool(as_int(r.abi_return)) is True
    # f() -> true
    r = harness.call(app, "f()")
    assert bool(as_int(r.abi_return)) is True
    # f() -> true
    r = harness.call(app, "f()")
    assert bool(as_int(r.abi_return)) is True

def test_block_difficulty(harness):
    """state/contracts/block_difficulty.sol — difficulty == prevrandao
    post-Paris (same EVM opcode): an opted-in Algorand seed, nonzero for this window."""
    app = harness.compile_and_deploy("state/contracts/block_difficulty.sol", evm_version='london')
    r = harness.call(app, "f()")
    assert as_int(r.abi_return) != 0

def test_block_difficulty_post_paris(harness):
    """state/contracts/block_difficulty_post_paris.sol — same block-seed
    lowering as block.prevrandao."""
    app = harness.compile_and_deploy("state/contracts/block_difficulty_post_paris.sol")
    r = harness.call(app, "f()")
    assert as_int(r.abi_return) != 0

def test_block_gaslimit(harness):
    app = harness.compile_and_deploy(
        "state/contracts/block_gaslimit.sol",
        extra_args=["--evm-block-gas-limit", "20000000"],
    )
    # Explicitly replay the upstream EVM environment value.
    assert as_int(harness.call(app, "f()").abi_return) == 20000000
    assert as_int(harness.call(app, "f()").abi_return) == 20000000
    assert as_int(harness.call(app, "f()").abi_return) == 20000000

def test_block_gaslimit_unconfigured(harness):
    """Without --evm-block-gas-limit: GroupSize x 700 (the group's pooled app-call
    budget when every transaction is an app call) — constant within an execution, unlike
    the shrinking OpcodeBudget remainder. Single-txn group -> 700."""
    app = harness.compile_and_deploy("state/contracts/block_gaslimit.sol")
    assert as_int(harness.call(app, "f()").abi_return) == 700
    assert as_int(harness.call(app, "f()").abi_return) == 700

def test_block_number(harness):
    app = harness.compile_and_deploy("state/contracts/block_number.sol")
    # f() -> true
    r = harness.call(app, "f()")
    assert bool(as_int(r.abi_return)) is True
    # f() -> true
    r = harness.call(app, "f()")
    assert bool(as_int(r.abi_return)) is True

def test_block_prevrandao(harness):
    app = harness.compile_and_deploy("state/contracts/block_prevrandao.sol")
    # f() -> true
    r = harness.call(app, "f()")
    assert bool(as_int(r.abi_return)) is True

def test_block_prevrandao_pre_paris(harness):
    app = harness.compile_and_deploy("state/contracts/block_prevrandao_pre_paris.sol", evm_version='london')
    # f() -> true
    r = harness.call(app, "f()")
    assert bool(as_int(r.abi_return)) is True

def test_block_timestamp(harness):
    app = harness.compile_and_deploy("state/contracts/block_timestamp.sol")
    # f() -> true
    r = harness.call(app, "f()")
    assert bool(as_int(r.abi_return)) is True
    # f() -> true
    r = harness.call(app, "f()")
    assert bool(as_int(r.abi_return)) is True

def test_blockhash_basic(harness):
    # By design, a compile error: blockhash(): AVM has no EVM block hash (docs/src/content/docs/evm/).
    with pytest.raises(CompileError, match=r"blockhash\(\)"):
        harness.compile_and_deploy('state/contracts/blockhash_basic.sol')

def test_gasleft(harness):
    app = harness.compile_and_deploy("state/contracts/gasleft.sol")
    # f() -> true
    r = harness.call(app, "f()")
    assert bool(as_int(r.abi_return)) is True
    # f() -> true
    r = harness.call(app, "f()")
    assert bool(as_int(r.abi_return)) is True
    # f() -> true
    r = harness.call(app, "f()")
    assert bool(as_int(r.abi_return)) is True

def test_msg_data(harness):
    """state/contracts/msg_data.sol

    ARCH NOTE: EVM msg.data is a contiguous calldata blob
    (selector + abi-encoded args). AVM ApplicationArgs are slot-based;
    puya-sol's msg.data implementation reconstructs an EVM-style blob by
    concatenating ApplicationArgs[0] (selector) with ApplicationArgs[1..].
    Selectors differ (ARC4 sha512_256 vs EVM keccak256) and individual
    arg encodings follow ARC4 widths (uint256→32B, bool→1B), so the exact
    bytes won't match the EVM expected values — but the layout is
    reconstructible.
    """
    app = harness.compile_and_deploy("state/contracts/msg_data.sol")
    # f() takes no args → msg.data is exactly the 4-byte selector.
    r = harness.call(app, "f()")
    assert len(bytes(r.abi_return)) == 4
    # g(uint256, bool): selector (4) + uint256 (32) + bool (1) = 37 bytes.
    r = harness.call(app, "g(uint256,bool)", 1234, True)
    assert len(bytes(r.abi_return)) == 4 + 32 + 1

def test_msg_sender(harness):
    app = harness.compile_and_deploy("state/contracts/msg_sender.sol")
    # f() -> true
    r = harness.call(app, "f()")
    assert bool(as_int(r.abi_return)) is True

def test_msg_sig(harness):
    """state/contracts/msg_sig.sol — msg.sig is the 4-byte selector. On AVM
    selectors are sha512_256-based (ARC4), not keccak256, so the EVM
    expected values don't apply. Just verify the call returns 4 bytes."""
    app = harness.compile_and_deploy("state/contracts/msg_sig.sol")
    assert len(bytes(harness.call(app, "f()").abi_return)) == 4
    assert len(bytes(harness.call(app, "g()").abi_return)) == 4

def test_msg_value(harness):
    """state/contracts/msg_value.sol — msg.value = payment amount in
    microalgos on AVM. 12 ether (= 12 * 10^18 microalgos) is more than the
    test account holds; use a representative value."""
    app = harness.compile_and_deploy("state/contracts/msg_value.sol")
    assert as_int(harness.call(app, "f()").abi_return) == 0
    assert as_int(harness.call(app, "f()", payment_wei=12_000).abi_return) == 12_000

def test_tx_gasprice(harness):
    app = harness.compile_and_deploy("state/contracts/tx_gasprice.sol")
    # f() -> true
    r = harness.call(app, "f()")
    assert bool(as_int(r.abi_return)) is True
    # f() -> true
    r = harness.call(app, "f()")
    assert bool(as_int(r.abi_return)) is True
    # f() -> true
    r = harness.call(app, "f()")
    assert bool(as_int(r.abi_return)) is True

def test_tx_origin(harness):
    # By design, a compile error: tx.origin: AVM has no origin distinct from msg.sender (docs/src/content/docs/evm/).
    with pytest.raises(CompileError, match=r"tx\.origin"):
        harness.compile_and_deploy("state/contracts/tx_origin.sol")

def test_uncalled_blobhash(harness):
    """state/contracts/uncalled_blobhash.sol — EVM blobhash opcode has no
    AVM analog; verify the call doesn't revert."""
    # By design, a compile error: blobhash(): AVM has no blob transactions.
    with pytest.raises(CompileError, match=r"blobhash\(\)"):
        harness.compile_and_deploy("state/contracts/uncalled_blobhash.sol")

def test_uncalled_blockhash(harness):
    """state/contracts/uncalled_blockhash.sol — EVM blockhash; verify success."""
    # By design, a compile error: blockhash(): AVM has no EVM block hash (docs/src/content/docs/evm/).
    with pytest.raises(CompileError, match=r"blockhash\(\)"):
        harness.compile_and_deploy("state/contracts/uncalled_blockhash.sol")
