"""The EVM profile's caller: an Ethereum key E acts through the LogicSig account A(E) of the compiler's default xchain
template (src/driver/XchainTemplate.h), signing the EIP-712 digest of each transaction ID (the group ID in a group),
and names itself with the owner claim, a note that starts with "xchain:b" and E. Under
--contract-abi evm an Algorand account has no msg.sender, so the harness calls and deploys EVM-profile applications
from such an account."""
import base64
import hashlib
import os

from algosdk import transaction
from algosdk.atomic_transaction_composer import TransactionSigner
from algosdk.encoding import encode_address
from eth_keys import keys
from eth_utils import keccak

# AlgoXEvmLsig of algorandfoundation/xchain-accounts at ce3e1f4, assembled with the owner placeholder ee x20.
TEMPLATE = bytes.fromhex(
    "0b260114eeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeee320481011241007931172d495700018001011244495701204b015721204f02"
    "814155811b098020612f2598ebd964c16ba67a8b06d6f08ce24ab0911f0ff5a267a22fe01e6873344f04500280221901cef8b9829414"
    "ba4a13ea8f8c442b747ffe119c643d2213d22b4e137036a2d5734c50024c4f034f0307005002570c14281243320b42ff84")
PLACEHOLDER = bytes.fromhex("ee" * 20)
DOMAIN = keccak(keccak(b"EIP712Domain(string name,string version)") + keccak(b"Algorand x EVM") + keccak(b"1"))
TYPEHASH = keccak(b"Algorand Transaction(bytes32 Transaction ID)")
FUNDING = 100_000_000_000  # microAlgos; fees, payments and minimum balances of every call a test process sends


def xchain_address(identity: bytes) -> str:
    """A(E): the account a payment to the 20-byte Ethereum identity E reaches under the default template."""
    return encode_address(hashlib.new("sha512_256", b"Program" + TEMPLATE.replace(PLACEHOLDER, identity)).digest())


def signature_arg(key, payload: bytes) -> bytes:
    """The template's argument 0: type byte 0x01, then r, s and v (27 or 28) of the EIP-712 digest of `payload`."""
    signature = key.sign_msg_hash(keccak(b"\x19\x01" + DOMAIN + keccak(TYPEHASH + payload)))
    return b"\x01" + signature.r.to_bytes(32, "big") + signature.s.to_bytes(32, "big") + bytes([signature.v + 27])


class EthereumKeySigner(TransactionSigner):
    """Signs A(E)'s transactions as the template checks: one signature over the transaction ID, or over the group ID
    when the group has more than one transaction."""

    def __init__(self, key, program: bytes):
        self.key, self.program = key, program

    def sign_transactions(self, txn_group, indexes):
        group = txn_group[0].group
        payload = group if len(txn_group) > 1 else base64.b32decode(txn_group[0].get_txid() + "====")
        lsig = transaction.LogicSigAccount(self.program, args=[signature_arg(self.key, payload)])
        return [transaction.LogicSigTransaction(txn_group[i], lsig.lsig) for i in indexes]


class EthereumUser:
    """E, its LogicSig program and A(E), with the attributes the harness reads from an account (`address`,
    `signer`) and the owner the claim names (`xchain_owner`)."""

    def __init__(self, key=None):
        self.key = key or keys.PrivateKey(os.urandom(32))
        self.identity = self.key.public_key.to_canonical_address()
        self.program = TEMPLATE.replace(PLACEHOLDER, self.identity)
        self.address = xchain_address(self.identity)
        self.signer = EthereumKeySigner(self.key, self.program)
        self.xchain_owner = self.identity
        self.private_key = None


def sign(account, txn):
    """`txn` signed by `account`: its own signer (an xchain account) or its Ed25519 key."""
    signer = getattr(account, "signer", None)
    return signer.sign_transactions([txn], [0])[0] if signer is not None else txn.sign(account.private_key)


CLAIM_PREFIX = b"xchain:b"  # ARC-2: dapp `xchain`, format `b` (arbitrary bytes)


def claim_note(account) -> bytes:
    """A call's note: from an xchain account, the owner claim (CLAIM_PREFIX ++ the 20 owner bytes) and then 8
    random bytes that keep identical calls distinct; from any other account, the 8 random bytes alone."""
    owner = getattr(account, "xchain_owner", None)
    return (CLAIM_PREFIX + owner if owner is not None else b"") + os.urandom(8)


class EvmCaller:
    """The LocalNet surface with A(E) as the account: calls and deployments of EVM-profile applications."""

    def __init__(self, localnet, user: EthereumUser):
        self._localnet = localnet
        self.account = user

    def __getattr__(self, name):
        return getattr(self._localnet, name)


def funded_user(localnet, amount: int = FUNDING) -> EthereumUser:
    """A new Ethereum key whose A(E) holds `amount` microAlgos, its signer known to the LocalNet client."""
    user = EthereumUser()
    fund = transaction.PaymentTxn(localnet.account.address, localnet.suggested_params(), user.address, amount,
                                  note=os.urandom(8))
    transaction.wait_for_confirmation(localnet.algod, localnet.algod.send_transaction(sign(localnet.account, fund)), 4)
    localnet.client.account.set_signer(user.address, user.signer)
    return user


def evm_caller(localnet) -> EvmCaller:
    """The caller of EVM-profile applications on `localnet`: the Ethereum user a test acts as (an xchain account
    put in `localnet.account`), else this process's own, created and funded on first use."""
    if getattr(localnet.account, "xchain_owner", None) is not None:
        return EvmCaller(localnet, localnet.account)
    caller = getattr(localnet, "_evm_caller", None)
    if caller is None:
        caller = EvmCaller(localnet, funded_user(localnet))
        localnet._evm_caller = caller
    return caller
