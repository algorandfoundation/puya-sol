"""Addresses losing or keeping the wrong bytes.

Expectations measured on solc 0.8.34 + py-evm (legacy and via-IR agree).
"""
import pytest
from algosdk.encoding import decode_address
from eth_abi import encode
from framework import as_int
from framework.dual import invoke

SOURCE = "puyasolRegression/contracts/address_width.sol"
ADDRESS_WORDS = "ARC4 profile address words (docs/src/content/docs/evm/, Address words)"


def deploy_caller(harness):
    return harness.deploy(harness.compile(SOURCE), "AccountCaller", postinit_inner_txns=2,
                          extra_funding_microalgos=5_000_000)


def values(result):
    return tuple(as_int(v) if isinstance(v, int) and not isinstance(v, bool) else v for v in result.abi_return)


def test_named_low_level_calls_pass_accounts(harness):
    # EVM: 5, 12, then 42. The ARC4 arguments were decoded from the EVM encoding
    # (20-byte addresses), so mint credited a keyless account.
    app = deploy_caller(harness)
    assert as_int(harness.call(app, "s2()", extra_fee=10_000).abi_return) == 5
    assert as_int(harness.call(app, "s4()", extra_fee=10_000).abi_return) == 12
    # A struct operand, in memory a Yul FMP read observes.
    assert as_int(harness.call(app, "s7()", extra_fee=10_000).abi_return) == 42
    # An EVM-namespace address is its own account: the return data is EVM's.
    assert bytes(harness.call(app, "raw()", extra_fee=10_000).abi_return) == (0xA11CE).to_bytes(32, "big")


def test_self_call_passes_accounts(harness):
    # EVM: 2 (encodeCall, then encodeWithSignature naming the same function).
    app = harness.compile_and_deploy(SOURCE, "AccountSelf")
    assert as_int(harness.call(app, "s6()", extra_fee=10_000).abi_return) == 2


def test_returned_addresses(harness):
    """An ABI address word is the whole account under algorand addresses: a returned account decodes whole."""
    # EVM: (true, true), true, (true, 9).
    app = deploy_caller(harness)
    call = lambda sig: harness.call(app, sig, extra_fee=10_000)
    assert values(call("s1()")) == (True, True)
    assert call("s3()").abi_return is True
    assert values(call("s5()")) == (True, 9)


def test_yul_written_address_is_160_bits(harness):
    # EVM profile. EVM: (true, false), 7, true, true, 0x00..ff (20 bytes of ff),
    # abi.encode cleaned, and Yul still reads the dirty word (2**256 - 1, true).
    packed = harness.compile_and_deploy("puyasolRegression/contracts/evm/packed_address_cleanup.sol", "PackedAddressCleanup",
                                        fund_wei=30_000_000, extra_args=["--contract-abi", "evm"])
    check = lambda sig, returns=("bool",): invoke(harness, packed, "evm", sig, (), returns)
    assert check("fromBytes()", ["bool", "bool"]) == (True, False)
    assert check("keyed()", ["uint256"]) == (7,)
    assert check("zeroGuard()") == (True,)
    app = harness.compile_and_deploy(SOURCE, "YulAddressCleanup", fund_wei=30_000_000,
                                     extra_args=["--contract-abi", "evm"])
    check = lambda sig, returns=("bool",): invoke(harness, app, "evm", sig, (), returns)
    assert check("dirtyAddr()") == (True,)
    assert check("dirtyReturn()", ["address"])[0].lower() == "0x" + "ff" * 20
    assert check("dirtyEncode()", ["bytes"]) == (bytes(12) + b"\xff" * 20,)
    assert check("dirtyYulRead()", ["uint256", "bool"]) == (2**256 - 1, True)


@pytest.mark.xfail(strict=True, reason=ADDRESS_WORDS + ": a Yul word assigned to an address is the whole account", raises=AssertionError)
def test_arc4_yul_written_address(harness):
    # EVM: true.
    app = harness.compile_and_deploy(SOURCE, "YulAddressCleanup")
    assert harness.call(app, "dirtyAddr()").abi_return is True


def deploy_m13(harness):
    return harness.compile_and_deploy(SOURCE, "WordMemoryAccounts")


def test_word_memory_keeps_accounts(harness):
    # ARC4 profile; the Yul FMP read selects word geometry. EVM: true, true,
    # [sender, this], abi.encode of [sender].
    app = deploy_m13(harness)
    sender = decode_address(harness.localnet.account.address)
    assert harness.call(app, "arr()").abi_return is True
    assert harness.call(app, "field()").abi_return is True
    listed = harness.call(app, "list()").abi_return
    assert [decode_address(a) for a in listed] == [sender, bytes(24) + app.app_id.to_bytes(8, "big")]
    # Under algorand addresses abi.encode writes the whole account.
    assert bytes(harness.call(app, "encoded()").abi_return) == encode(["bytes32[]"], [[sender]])


@pytest.mark.xfail(strict=True, reason=ADDRESS_WORDS + ": an address memory word holds the whole account", raises=AssertionError)
def test_yul_reads_memory_address(harness):
    # EVM: uint160(sender).
    app = deploy_m13(harness)
    sender = decode_address(harness.localnet.account.address)
    assert as_int(harness.call(app, "yulSees()").abi_return) == int.from_bytes(sender[-20:], "big")
