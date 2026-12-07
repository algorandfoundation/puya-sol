"""Canonical transient words, explicit native-address shadow, and no persistent cells or scratch."""


import pytest

from framework import as_int
from framework.dual import dual_call


def _call(harness, app, abi, sig, args=(), returns=()):
    return dual_call(harness, app, abi, sig, args, returns, extra_fee=30_000, budget_pool=14, signed=True,
                     types=["uint256"] * len(args))


def test_packed_transient_addresses_need_evm_addresses(harness):
    """TransientWords packs transient addresses beside other fields: no 20-byte form under algorand addresses."""
    from framework.compile import CompileError
    with pytest.raises(CompileError) as error:
        harness.compile("puyasolRegression/contracts/evm/rev_2_transient_words.sol")
    assert "packed beside other fields in one transient slot" in error.value.stdout + error.value.stderr


@pytest.mark.parametrize("abi", ["evm"])
@pytest.mark.parametrize("via_yul_behavior", [False, True])
def test_canonical_transient_words(harness, abi, via_yul_behavior):
    artifacts = harness.compile(
        "puyasolRegression/contracts/evm/rev_2_transient_words.sol",
        extra_args=["--contract-abi", abi],
        via_yul_behavior=via_yul_behavior,
    )
    roots = harness.awst()
    for root in roots:
        if root.get("name") in ("TransientWords", "TransientReverse", "TransientLeft"):
            # Transient words and address shadows are boxes: no shadow slot (99); slot 5 is the cleanup flag.
            assert 99 not in (root.get("reserved_scratch_space") or [])
    app = harness.deploy(artifacts, "TransientWords")
    schema = app.app_spec.state.schema.global_state
    assert (schema.ints, schema.bytes) == (0, 0)

    def call(sig, args=(), returns=("bool",)):
        return _call(harness, app, abi, sig, args, returns)

    assert call("layoutA()", returns=("uint256",) * 4) == (0, 2, 22, 30)
    assert call("layoutB()", returns=("uint256",) * 5) == (32, 52, 64, 67, 70)
    assert call("layoutC()", returns=("uint256",) * 4) == (96, 104, 128, 144)
    assert call("empty()") == (1,)
    assert call("typed()", returns=("bool", "bool", "int24", "bytes3")) == (1, 1, -8388607, bytes.fromhex("123456"))
    assert call("empty()") == (1,)  # A later app call starts with no transient state.
    word0 = (1 << 240) | (0x0102030405060708 << 176) | (0x1234 << 16) | 0xFFFE
    word1 = (0x0102030405060708090A0B0C << 160) | 0x5678
    word2 = (0x123456 << 24) | 0xFFFFFE
    assert call("canonicalWords()", returns=("uint256",) * 3) == (word0, word1, word2)
    assert call("fromRaw(uint256,uint256,uint256)", (word0, word1, word2),
                ("bool", "int24", "bytes3")) == (1, -2, bytes.fromhex("123456"))
    # The EVM profile's msg.sender is already its low 20 bytes.
    assert call("afterRaw()", returns=("bool",) * 4) == (1, 1, 1, 1)
    assert call("effectful()", returns=("int16", "bool", "bool")) == (2, 1, 1)
    assert call("clear()") == (1,)
    assert call("empty()") == (1,)

    reverse = harness.deploy(artifacts, "TransientReverse")
    assert _call(harness, reverse, abi, "layout()", returns=("uint256",) * 4) == (0, 20, 28, 29)
    assert _call(harness, reverse, abi, "check()", returns=("bool",)) == (1,)


@pytest.mark.parametrize("pages", [88, 89, 100, 234])
def test_transient_words_with_maximum_memory_reservation(harness, pages):
    app = harness.compile_and_deploy(
        "puyasolRegression/contracts/evm/rev_2_transient_words.sol", "TransientWords",
        extra_args=["--evm-memory-slots", str(pages), "--contract-abi", "evm"],
    )
    assert _call(harness, app, "evm", "typed()", returns=("bool", "bool", "int24", "bytes3")) == (
        1, 1, -8388607, bytes.fromhex("123456"))


def test_transient_declarations_have_no_capacity_limit(harness):
    """Six declared words (the former 5-slot cap): f = 7, a = 8 in one call, f + a = 15; the next call reads 0."""
    app = harness.compile_and_deploy("puyasolRegression/contracts/rev_2_transient_capacity.sol")
    assert as_int(harness.call(app, "roundTrip(uint256)", 7).abi_return) == 15
    assert as_int(harness.call(app, "read()").abi_return) == 0


@pytest.mark.parametrize("abi", ["arc4", "evm"])
def test_full_native_transient_addresses_in_both_profiles(harness, abi):
    """ARC4 (algorand addresses): an address packed beside a uint96 has no 20-byte form, a compile error. EVM (evm
    addresses, 160 bits): Txn.sender() is msg.sender, a 160-bit identity, so packed beside a uint96 it is kept
    whole; the neighbours are intact."""
    source = "puyasolRegression/contracts/evm/rev_2_transient_native_addresses.sol"
    if abi == "arc4":
        from framework.compile import CompileError
        with pytest.raises(CompileError) as error:
            harness.compile(source)
        assert "packed beside other fields in one transient slot" in error.value.stdout + error.value.stderr
        return
    app = harness.compile_and_deploy(source, extra_args=["--contract-abi", abi])
    assert _call(harness, app, abi, "check()", returns=("bool",) * 4) == (True, False, True, True)
