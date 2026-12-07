"""CCTP v1 joint lane, AVM leg: signed messages in the compiler's address model.

puya-sol identifies an application as ``bzero(24) ++ itob(app id)`` (a calling
app's msg.sender, a call target), while a historical CCTP message carries the
local TokenMessenger's 20-byte Ethereum address (``recipient`` for
receiveMessage, ``sender`` for replaceMessage).  The AVM leg therefore rewrites
every 32-byte occurrence of a configured contract's historical address in a
message to its application form, and re-signs the attestation over the
rewritten bytes with harness keys standing in for the historical attesters:

- each historical attester (constructor, enableAttester/disableAttester) gets a
  deterministic key; the keys are drawn so their addresses sort like the
  historical ones, so CCTP's increasing-signer-order check behaves as it did;
- an attestation slot is re-signed only when its original signer is a known
  attester; any other slot keeps its bytes, so an attestation that was invalid
  historically stays invalid.

The EVM leg replays the original bytes and keys; the differ folds the harness
attesters back to the historical addresses (``attester_folds``).
"""
from __future__ import annotations

from typing import Any, Callable

from Crypto.Hash import keccak
from eth_keys import keys

SECP256K1_N = 0xFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFEBAAEDCE6AF48A03BBFD25E8CD0364141
SIGNATURE_LENGTH = 65
ATTESTER_SIGS = ("enableAttester(address)", "disableAttester(address)")
# Message arguments per signature: (message index, attestation index, other
# bytes32 argument indices rewritten like message fields).
MESSAGE_ARGS = {
    "receiveMessage(bytes,bytes)": (0, 1, ()),
    "replaceMessage(bytes,bytes,bytes,bytes32)": (0, 1, (3,)),
    "replaceDepositForBurn(bytes,bytes,bytes32,bytes32)": (0, 1, (2, 3)),
}


def _keccak(data: bytes) -> bytes:
    return keccak.new(digest_bits=256, data=data).digest()


def _signer(digest: bytes, signature: bytes) -> bytes | None:
    r, s, v = (int.from_bytes(signature[:32], "big"),
               int.from_bytes(signature[32:64], "big"), signature[64])
    if v not in (27, 28):
        return None
    try:
        public = keys.Signature(vrs=(v - 27, r, s)).recover_public_key_from_msg_hash(digest)
    except Exception:
        return None
    return public.to_canonical_address()


def _sign(key: keys.PrivateKey, digest: bytes) -> bytes:
    signature = key.sign_msg_hash(digest)
    r, s, v = signature.r, signature.s, signature.v
    if s > SECP256K1_N // 2:  # OpenZeppelin ECDSA rejects the high-s form
        s, v = SECP256K1_N - s, v ^ 1
    return r.to_bytes(32, "big") + s.to_bytes(32, "big") + bytes([v + 27])


class ConventionMessages:
    def __init__(self, attesters: list[bytes], app_addresses: dict[bytes, bytes]):
        """`attesters`: historical 20-byte attester addresses; `app_addresses`:
        a configured contract's historical 20-byte address -> its 32-byte app form."""
        self.keys: dict[bytes, keys.PrivateKey] = {}
        previous = -1
        for historical in sorted(set(attesters), key=lambda a: int.from_bytes(a, "big")):
            counter = 0
            while True:
                key = keys.PrivateKey(_keccak(b"cctp-oracle-attester:" + historical
                                              + counter.to_bytes(4, "big")))
                address = int.from_bytes(key.public_key.to_canonical_address(), "big")
                if address > previous:
                    break
                counter += 1
            previous = address
            self.keys[historical] = key
        self.app_words = {bytes(12) + h: a for h, a in app_addresses.items()}

    def harness_address(self, historical: bytes) -> bytes | None:
        key = self.keys.get(historical)
        return key.public_key.to_canonical_address() if key else None

    def attester_folds(self) -> dict[str, str]:
        """Harness attester address -> historical address (lowercase 0x hex)."""
        return {"0x" + self.harness_address(h).hex(): "0x" + h.hex() for h in self.keys}

    def rewrite(self, data: bytes) -> bytes:
        for historical, app in self.app_words.items():
            data = data.replace(historical, app)
        return data

    def resign(self, original: bytes, rewritten: bytes, attestation: bytes) -> bytes:
        if len(attestation) % SIGNATURE_LENGTH:
            return attestation
        old_digest, new_digest = _keccak(original), _keccak(rewritten)
        slots = []
        for i in range(0, len(attestation), SIGNATURE_LENGTH):
            slot = attestation[i:i + SIGNATURE_LENGTH]
            key = self.keys.get(_signer(old_digest, slot) or b"")
            slots.append(_sign(key, new_digest) if key else slot)
        return b"".join(slots)

    def apply(self, signature: str, values: list[Any]) -> list[Any]:
        layout = MESSAGE_ARGS.get(signature)
        if layout is None:
            return values
        message, attestation, words = layout
        values = list(values)
        original = values[message]
        values[message] = self.rewrite(original)
        values[attestation] = self.resign(original, values[message], values[attestation])
        for index in words:
            values[index] = self.rewrite(values[index])
        return values


def historical_attesters(transmitter_calls: dict, raw_address: Callable[[Any], str],
                         ctor_attester_index: int = 1) -> list[bytes]:
    """Every attester the transmitter's history names: the constructor's and each
    enableAttester/disableAttester argument."""
    found = []
    ctor = (transmitter_calls.get("meta") or {}).get("ctor_args") or []
    candidates = [ctor[ctor_attester_index]] if len(ctor) > ctor_attester_index else []
    candidates += [c["args"][0] for c in transmitter_calls["calls"]
                   if c.get("sig") in ATTESTER_SIGS and c.get("args")]
    for value in candidates:
        if isinstance(value, dict) and set(value) == {"__addr__"}:
            found.append(bytes.fromhex(raw_address(value["__addr__"])[2:]))
    return found
