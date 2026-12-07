"""A logic signature's entry function takes the transaction's arguments as its parameters: parameter i is argument i,
ARC-4 encoded, and an argument of the wrong length, or a missing one, fails the program (Puya reads a LogicSignature
program's parameters with `arg i`). The hash lock below approves a payment to `payee` when the preimage hashes to
`digest`, the fee is at most `maxFee` and the nonce is 7."""
import hashlib
import os

import pytest
from algosdk import encoding, transaction
from algosdk.error import AlgodHTTPError

from framework.dual import compile_source

SOURCE = """
    import {LogicSig, Txn, Group} from "libs/AVM.sol";
    contract HashLock is LogicSig {
        function approve(bytes32 digest, bytes memory preimage, uint64 maxFee, uint256 nonce, address payee)
            external view logicsig returns (bool)
        {
            return sha256(preimage) == digest && Txn.fee() <= maxFee && nonce == 7
                && Group.txnReceiver(Txn.groupIndex()) == payee;
        }
    }
"""
PREIMAGE = b"open sesame"


def arc4_bytes(value: bytes) -> bytes:
    return len(value).to_bytes(2, "big") + value


@pytest.fixture(scope="module")
def program(tmp_path_factory):
    tmp_path = tmp_path_factory.mktemp("hashlock")
    result, _, output = compile_source(tmp_path, SOURCE, backend=True)
    assert result.returncode == 0, result.stdout + result.stderr
    return (output / "HashLock.bin").read_bytes()


def pay_from(harness, program, args):
    algod, funder = harness.localnet.algod, harness.localnet.account
    lsig = transaction.LogicSigAccount(program, args=args)
    funding = transaction.PaymentTxn(funder.address, algod.suggested_params(), lsig.address(), 1_000_000,
                                     note=os.urandom(8))
    transaction.wait_for_confirmation(algod, algod.send_transaction(funding.sign(funder.private_key)), 4)
    params = algod.suggested_params()
    params.flat_fee, params.fee = True, 1_000
    payment = transaction.PaymentTxn(lsig.address(), params, funder.address, 1_000, note=os.urandom(8))
    transaction.wait_for_confirmation(algod, algod.send_transaction(transaction.LogicSigTransaction(payment, lsig)), 4)


def good_args(harness):
    return [hashlib.sha256(PREIMAGE).digest(), arc4_bytes(PREIMAGE), (1_000).to_bytes(8, "big"),
            (7).to_bytes(32, "big"), encoding.decode_address(harness.localnet.account.address)]


def test_the_arguments_are_the_entry_parameters(harness, program):
    pay_from(harness, program, good_args(harness))


@pytest.mark.parametrize("index, value", [
    (1, arc4_bytes(b"open sesamE")),   # another preimage
    (2, (999).to_bytes(8, "big")),     # a fee limit below the fee
    (3, (8).to_bytes(32, "big")),      # another nonce
], ids=["preimage", "fee", "nonce"])
def test_a_false_entry_rejects_the_transaction(harness, program, index, value):
    args = good_args(harness)
    args[index] = value
    with pytest.raises(AlgodHTTPError, match="rejected by logic") as rejected:
        pay_from(harness, program, args)
    assert "err=" not in str(rejected.value)  # the program ran to its end and returned false


@pytest.mark.parametrize("index, value", [
    (0, hashlib.sha256(PREIMAGE).digest()[:31]),    # bytes32 of 31 bytes
    (1, arc4_bytes(PREIMAGE)[:-1]),                 # a length prefix over the bytes that follow
    (2, (1_000).to_bytes(4, "big")),                # uint64 of 4 bytes
    (3, (7).to_bytes(8, "big")),                    # uint256 of 8 bytes
], ids=["bytes32", "bytes", "uint64", "uint256"])
def test_an_argument_of_the_wrong_length_fails(harness, program, index, value):
    args = good_args(harness)
    args[index] = value
    with pytest.raises(AlgodHTTPError, match="rejected by logic err=assert failed"):
        pay_from(harness, program, args)


def test_a_missing_argument_fails(harness, program):
    with pytest.raises(AlgodHTTPError, match=r"rejected by logic err=cannot load arg\[4\] of 4"):
        pay_from(harness, program, good_args(harness)[:4])


NARROW = """
    import {LogicSig} from "libs/AVM.sol";
    contract Narrow is LogicSig {
        function approve(uint8 tag, int16 delta) external pure logicsig returns (bool) {
            return tag == 3 && delta == -2;
        }
    }
"""


def word(value: int) -> bytes:
    """A uint64 argument: an integer's 64-bit two's complement."""
    return (value % 2**64).to_bytes(8, "big")


@pytest.mark.parametrize("args, rejection", [
    ([word(3), word(-2)], None),
    ([word(3), word(2)], "returns false"),                              # delta 2
    ([word(259), word(-2)], "rejected by logic err="),                  # tag over 8 bits
    ([word(3), word(-2**15 - 1)], "rejected by logic err="),            # delta below int16
    ([(3).to_bytes(1, "big"), word(-2)], "rejected by logic err=assert failed"),  # tag of 1 byte
], ids=["approve", "false", "tag-width", "delta-width", "tag-length"])
def test_narrow_parameters_are_uint64_words_with_their_width_checked(harness, tmp_path, args, rejection):
    """As in an application method's ARC-4 signature, a `uint8` or `int16` parameter is a `uint64` argument (a signed
    one its 64-bit two's complement) whose declared width is checked."""
    result, _, output = compile_source(tmp_path, NARROW, backend=True)
    assert result.returncode == 0, result.stdout + result.stderr
    program = (output / "Narrow.bin").read_bytes()
    if rejection is None:
        pay_from(harness, program, args)
        return
    with pytest.raises(AlgodHTTPError) as rejected:
        pay_from(harness, program, args)
    message = str(rejected.value).split(" invalid : ")[-1]
    if rejection == "returns false":  # the program ran to its end
        assert "rejected by logic" in message and "err=" not in message, message
    else:
        assert rejection in message, message


def test_parameters_need_the_arc4_profile(tmp_path):
    """Under --contract-abi evm an entry's parameters are what the EVM router decodes from calldata (a `uint256` is
    not an ARC-4 `uint256`, an `address` has 160 bits): an entry with parameters is refused there, and one without
    builds as before."""
    source = """
        import {LogicSig, Txn} from "libs/AVM.sol";
        contract NoArgs is LogicSig {
            function approve() external view logicsig returns (bool) { return Txn.fee() <= 1000; }
        }
        contract WithArgs is LogicSig {
            function approve(uint256 nonce) external view logicsig returns (bool) { return nonce == 7; }
        }"""
    result, _, _ = compile_source(tmp_path, source, extra=("--contract-abi", "evm"))
    output = result.stdout + result.stderr
    assert result.returncode != 0
    assert "the entry of logic signature `WithArgs` takes parameters" in output, output
    assert "`NoArgs`" not in output, output
